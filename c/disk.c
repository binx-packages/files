/*
  disk.c: what BinX's own `fs` can't do yet: the kind of a file (and not that of
  what a link leads to), its dates and permissions, names that aren't UTF-8,
  links, and copies that share their blocks. places/disk.bx is its only user, and
  explains what each function gives.

  Nothing is kept between two calls, so any number of them can run at once, and
  in a program of their own (`"c": "isolated"`).

  Every path may be longer than the system takes (PATH_MAX): `enter` then goes
  there folder by folder. Every answer that can fail starts with a byte: `+`, or
  the letter of a failure, followed by what went wrong.
*/

#define _GNU_SOURCE
#define _DARWIN_C_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifdef __APPLE__
#include <sys/clonefile.h>
#else
#include <sys/ioctl.h>
#include <sys/syscall.h>
#ifndef FICLONE
#define FICLONE _IOW(0x94, 9, int)
#endif
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE 1
#endif
#endif

#include "binx.h"

/* The longest path that a call of the system takes, with its last 0. */
#ifdef __APPLE__
#define LONGEST 1024
#define ONLY_ENTER O_SEARCH
#define CHANGED(s) (s).st_mtimespec
#define READ_AT(s) (s).st_atimespec
#else
#define LONGEST 4096
#define ONLY_ENTER O_PATH
#define CHANGED(s) (s).st_mtim
#define READ_AT(s) (s).st_atim
#endif

/* ================================================================ failures */

static binx_result failed(int code) {
    char out[96];
    char letter = 'o';
    const char *what = NULL;
    switch (code) {
    case ENOENT: letter = 'n'; what = "no such file or folder"; break;
    case ESTALE: letter = 'n'; what = "something else took its place"; break;
    case ENOTDIR: letter = 'n'; what = "a part of the path isn't a folder"; break;
    case EACCES: case EPERM: letter = 'p'; what = "permission denied"; break;
    case EROFS: letter = 'p'; what = "the disk can only be read"; break;
    case EEXIST: letter = 'e'; what = "it exists already"; break;
    case ENOTEMPTY: letter = 'e'; what = "the folder is not empty"; break;
    case EISDIR: letter = 'e'; what = "it's a folder"; break;
    case ELOOP: letter = 'l'; what = "too many links, or a link where none is allowed"; break;
    case EXDEV: letter = 'x'; what = "it's on another disk"; break;
    case ENOSPC: letter = 'u'; what = "the disk is full"; break;
    case EDQUOT: letter = 'u'; what = "your part of the disk is full"; break;
    case EMFILE: case ENFILE: letter = 'u'; what = "too many files are open"; break;
    case ENOMEM: letter = 'u'; what = "not enough memory"; break;
    case ENAMETOOLONG: letter = 'i'; what = "the name is too long"; break;
    case EILSEQ: letter = 'i'; what = "this disk can't have such a name"; break;
    case EINVAL: letter = 'i'; what = "the name can't be used"; break;
    case EIO: letter = 'o'; what = "the disk couldn't be read or written"; break;
    }
    if (what) {
        snprintf(out, sizeof out, "%c%s", letter, what);
    } else {
        snprintf(out, sizeof out, "%csystem error %d", letter, code);
    }
    return binx_give(out, strlen(out));
}

static binx_result done(void) {
    return binx_give("+", 1);
}

/* ================================================================ paths */

/* A path that the system takes: `rest`, seen from the folder `from`. */
typedef struct {
    int from;
    char *rest;
    char *memory;
    char small[LONGEST];
} place;

static void leave(place *p) {
    int code = errno;
    if (p->from != AT_FDCWD) close(p->from);
    free(p->memory);
    errno = code;
}

/* False, with errno, when there is no way there. After true: `leave`. */
static bool enter(place *p, binx_bytes path) {
    p->from = AT_FDCWD;
    p->memory = NULL;
    if (path.len == 0) {
        errno = ENOENT;
        return false;
    }
    if (memchr(path.data, 0, path.len)) {
        errno = EINVAL;
        return false;
    }
    char *text = p->small;
    if (path.len >= LONGEST) {
        text = p->memory = malloc(path.len + 1);
        if (!text) {
            errno = ENOMEM;
            return false;
        }
    }
    memcpy(text, path.data, path.len);
    text[path.len] = 0;

    size_t left = path.len;
    while (left >= LONGEST) {
        /* The last `/` that fits, and the folder before it. */
        size_t cut = LONGEST - 1;
        while (cut > 0 && text[cut] != '/') cut--;
        if (cut == 0) {
            errno = ENAMETOOLONG;
            leave(p);
            return false;
        }
        text[cut] = 0;
        int next = openat(p->from, text, ONLY_ENTER | O_DIRECTORY | O_CLOEXEC);
        if (next < 0) {
            leave(p);
            return false;
        }
        if (p->from != AT_FDCWD) close(p->from);
        p->from = next;
        text += cut + 1;
        left -= cut + 1;
        while (left > 0 && *text == '/') {
            text++;
            left--;
        }
    }
    p->rest = left > 0 ? text : ".";
    return true;
}

/* ================================================================ answers */

typedef struct {
    char *data;
    size_t len;
    size_t room;
    bool full; /* there was no memory */
} text;

static char *more(text *t, size_t len) {
    if (t->full) return NULL;
    if (t->len + len > t->room) {
        size_t room = (t->len + len) * 2 + 1024;
        char *data = realloc(t->data, room);
        if (!data) {
            t->full = true;
            return NULL;
        }
        t->data = data;
        t->room = room;
    }
    char *at = t->data + t->len;
    t->len += len;
    return at;
}

static void add(text *t, const char *data, size_t len) {
    char *at = more(t, len);
    if (at) memcpy(at, data, len);
}

/* A number as `digits` bytes under 128, the lowest 7 bits first. */
static void add_number(text *t, uint64_t n, int digits) {
    char *at = more(t, (size_t)digits);
    if (!at) return;
    for (int i = 0; i < digits; i++) {
        at[i] = (char)(n & 127);
        n >>= 7;
    }
}

static binx_result answer(text *t) {
    binx_result out = t->full ? failed(ENOMEM) : binx_give(t->data, t->len);
    free(t->data);
    return out;
}

/* How many bytes the letter at `s` has, or 0 when it isn't UTF-8. */
static int letter(const unsigned char *s, size_t len) {
    unsigned a = s[0];
    if (a < 0x80) return 1;
    int size = a >= 0xC2 && a < 0xE0 ? 2 : a >= 0xE0 && a < 0xF0 ? 3 : a >= 0xF0 && a < 0xF5 ? 4 : 0;
    if (size == 0 || (size_t)size > len) return 0;
    for (int i = 1; i < size; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
    }
    if ((a == 0xE0 && s[1] < 0xA0) || (a == 0xED && s[1] > 0x9F)) return 0;
    if ((a == 0xF0 && s[1] < 0x90) || (a == 0xF4 && s[1] > 0x8F)) return 0;
    return size;
}

static bool is_text(const char *s, size_t len) {
    for (size_t i = 0; i < len;) {
        if ((unsigned char)s[i] < 0x80) {
            i++;
            continue;
        }
        int size = letter((const unsigned char *)s + i, len - i);
        if (size == 0) return false;
        i += (size_t)size;
    }
    return true;
}

/* As text for people: a byte that isn't UTF-8 becomes U+FFFD. */
static void add_shown(text *t, const char *s, size_t len) {
    for (size_t i = 0; i < len;) {
        int size = letter((const unsigned char *)s + i, len - i);
        if (size == 0) {
            add(t, "\xEF\xBF\xBD", 3);
            i++;
        } else {
            add(t, s + i, (size_t)size);
            i += (size_t)size;
        }
    }
}

static char kind_of(mode_t mode) {
    if (S_ISREG(mode)) return 'f';
    if (S_ISDIR(mode)) return 'd';
    if (S_ISLNK(mode)) return 'l';
    return 'o';
}

static void add_info(text *t, const struct stat *s) {
    add_number(t, (uint64_t)s->st_size, 10);
    add_number(t, (uint64_t)s->st_blocks * 512, 10);
    add_number(t, (uint64_t)((int64_t)CHANGED(*s).tv_sec * 1000000000 + CHANGED(*s).tv_nsec), 10);
    add_number(t, (uint64_t)((int64_t)READ_AT(*s).tv_sec * 1000000000 + READ_AT(*s).tv_nsec), 10);
    add_number(t, (uint64_t)(s->st_mode & 07777), 10);
    add_number(t, (uint64_t)s->st_uid, 10);
    add_number(t, (uint64_t)s->st_gid, 10);
    add_number(t, (uint64_t)s->st_nlink, 10);
    add_number(t, (uint64_t)s->st_dev, 10);
    add_number(t, (uint64_t)s->st_ino, 10);
}

/* ================================================================ a folder */

typedef struct {
    char *name;
    char kind; /* or 0 when the folder doesn't say */
    struct stat *known;
} item;

static int by_name(const void *a, const void *b) {
    return strcmp(((const item *)a)->name, ((const item *)b)->name);
}

#define SORTED 1 /* by name, byte by byte */
#define FOLLOW 2 /* what links lead to */
#define INFO 4   /* size, dates, permissions of each */
#define NO_LINK 8 /* fail when the folder itself is a link */

#ifdef __APPLE__
#include <sys/attr.h>
#include <sys/vnode.h>

static void take(char **from, void *to, size_t len) {
    memcpy(to, *from, len);
    *from += len;
}

/* Names, with what is known of each file, in one call for hundreds of them: about
   a third quicker than a question for each. Only for plain files: of a folder it
   says what is under another disk, and not that disk. False when this disk can't,
   and then nothing was read. */
static bool list_known(int fd, text *names, text *known, size_t *count) {
    struct attrlist want = {
        .bitmapcount = ATTR_BIT_MAP_COUNT,
        .commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_DEVID | ATTR_CMN_OBJTYPE | ATTR_CMN_MODTIME |
                      ATTR_CMN_ACCTIME | ATTR_CMN_OWNERID | ATTR_CMN_GRPID | ATTR_CMN_ACCESSMASK | ATTR_CMN_FILEID,
        .fileattr = ATTR_FILE_LINKCOUNT | ATTR_FILE_ALLOCSIZE | ATTR_FILE_DATALENGTH,
    };
    size_t room = 64 * 1024;
    char *some = malloc(room);
    int n = 0;
    while (some && (n = getattrlistbulk(fd, &want, some, room, 0)) > 0) {
        char *next = some;
        while (n-- > 0) {
            char *at = next;
            uint32_t len;
            attribute_set_t given;
            take(&at, &len, sizeof len);
            next += len;
            take(&at, &given, sizeof given);
            if (!(given.commonattr & ATTR_CMN_NAME)) continue;
            attrreference_t name;
            char *start = at;
            take(&at, &name, sizeof name);
            start += name.attr_dataoffset;

            /* The rest is there for a file, or it's asked again below. */
            struct stat s = {0};
            char kind = 0;
            if ((given.commonattr & want.commonattr) == want.commonattr &&
                (given.fileattr & want.fileattr) == want.fileattr) {
                fsobj_type_t type;
                take(&at, &s.st_dev, sizeof s.st_dev);
                take(&at, &type, sizeof type);
                take(&at, &s.st_mtimespec, sizeof(struct timespec));
                take(&at, &s.st_atimespec, sizeof(struct timespec));
                take(&at, &s.st_uid, sizeof s.st_uid);
                take(&at, &s.st_gid, sizeof s.st_gid);
                uint32_t mode, links;
                take(&at, &mode, sizeof mode);
                take(&at, &s.st_ino, sizeof(uint64_t));
                take(&at, &links, sizeof links);
                off_t taken;
                take(&at, &taken, sizeof taken);
                take(&at, &s.st_size, sizeof s.st_size);
                s.st_mode = (mode_t)((mode & 07777) | S_IFREG);
                s.st_nlink = (nlink_t)links;
                s.st_blocks = taken / 512;
                if (type == VREG) kind = 'f';
            }
            add(names, &kind, 1);
            add(names, start, strlen(start) + 1);
            add(known, (char *)&s, sizeof s);
            ++*count;
        }
    }
    int code = errno;
    free(some);
    errno = code;
    return some && n == 0;
}
#endif

/* Closing a DIR closes its fd too. */
static void shut(DIR *dir, int fd) {
    if (dir) {
        closedir(dir);
    } else {
        close(fd);
    }
}

binx_result files_list(binx_bytes path, binx_bytes prefix, int64_t flags) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int fd = openat(p.from, p.rest, O_RDONLY | O_DIRECTORY | O_CLOEXEC | (flags & NO_LINK ? O_NOFOLLOW : 0));
    int code = errno;
    leave(&p);
    if (fd < 0) return failed(code);
    struct stat own = {0};
    if (flags & FOLLOW && fstat(fd, &own) != 0) {
        code = errno;
        close(fd);
        return failed(code);
    }

    /* The names, one after the other, then where each starts. */
    text names = {0}, known = {0};
    size_t count = 0;
    bool all = false;
#ifdef __APPLE__
    all = flags & INFO && list_known(fd, &names, &known, &count);
#endif
    DIR *dir = NULL;
    if (!all && (count > 0 || !(dir = fdopendir(fd)))) {
        code = errno;
        free(names.data);
        free(known.data);
        close(fd);
        return failed(code);
    }
    struct dirent *e;
    while (errno = 0, !all && (e = readdir(dir))) {
        const char *n = e->d_name;
        if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) continue;
        char kind = e->d_type == DT_REG ? 'f' : e->d_type == DT_DIR ? 'd' : e->d_type == DT_LNK ? 'l' : e->d_type == DT_UNKNOWN ? 0 : 'o';
        add(&names, &kind, 1);
        add(&names, n, strlen(n) + 1);
        count++;
    }
    code = errno;
    item *items = NULL;
    if (code == 0 && (names.full || known.full || !(items = malloc((count + 1) * sizeof *items)))) code = ENOMEM;
    if (code != 0) {
        free(names.data);
        free(known.data);
        shut(dir, fd);
        return failed(code);
    }
    char *at = names.data;
    for (size_t i = 0; i < count; i++) {
        items[i].kind = at[0];
        items[i].name = at + 1;
        items[i].known = all && at[0] == 'f' ? (struct stat *)known.data + i : NULL;
        at += strlen(at + 1) + 2;
    }
    if (flags & SORTED) qsort(items, count, sizeof *items, by_name);

    bool prefix_is_text = is_text((const char *)prefix.data, prefix.len);
    text out = {0};
    add(&out, "+", 1);
    add_number(&out, (uint64_t)own.st_dev, 10);
    add_number(&out, (uint64_t)own.st_ino, 10);
    for (size_t i = 0; i < count; i++) {
        struct stat s;
        char kind = items[i].kind;
        char target = '-';
        bool info = false;
        if (items[i].known) {
            s = *items[i].known;
            info = true;
        } else if (kind == 0 || flags & INFO) {
            /* A file that has just gone is left out, as if it was never there. */
            if (fstatat(fd, items[i].name, &s, AT_SYMLINK_NOFOLLOW) != 0) {
                if (errno == ENOENT) continue;
                if (kind == 0) kind = 'o';
            } else {
                kind = kind_of(s.st_mode);
                info = (flags & INFO) != 0;
            }
        }
        if (kind == 'l' && flags & FOLLOW) {
            target = 'x';
            if (fstatat(fd, items[i].name, &s, 0) == 0) {
                target = kind_of(s.st_mode);
                info = true;
            }
        }
        size_t len = strlen(items[i].name);
        bool text_too = prefix_is_text && is_text(items[i].name, len);
        size_t head = out.len;
        char *h = more(&out, 10);
        if (!h) break;
        size_t start = out.len;
        if (text_too) {
            add(&out, (const char *)prefix.data, prefix.len);
            add(&out, items[i].name, len);
        } else {
            add_shown(&out, (const char *)prefix.data, prefix.len);
            add_shown(&out, items[i].name, len);
        }
        if (out.full) break;
        size_t shown = out.len - start;
        h = out.data + head;
        h[0] = kind;
        h[1] = target;
        h[2] = (char)((text_too ? 0 : 1) | (info ? 2 : 0));
        size_t before = shown;
        for (int k = 3; k < 7; k++, before >>= 7) h[k] = (char)(before & 127);

        /* The bytes themselves, when they aren't text: two letters for each. */
        size_t bytes = text_too ? 0 : (prefix.len + len) * 2;
        for (int k = 7; k < 10; k++, bytes >>= 7) h[k] = (char)(bytes & 127);
        if (!text_too) {
            for (size_t k = 0; k < prefix.len + len; k++) {
                unsigned char b = (unsigned char)(k < prefix.len ? prefix.data[k] : items[i].name[k - prefix.len]);
                char two[2] = {(char)('a' + (b >> 4)), (char)('a' + (b & 15))};
                add(&out, two, 2);
            }
        }
        if (info) add_info(&out, &s);
    }
    free(items);
    free(names.data);
    free(known.data);
    shut(dir, fd);
    return answer(&out);
}

/* ================================================================ one file */

binx_result files_info(binx_bytes path, bool follow) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    struct stat s;
    int code = fstatat(p.from, p.rest, &s, follow ? 0 : AT_SYMLINK_NOFOLLOW) == 0 ? 0 : errno;
    leave(&p);
    if (code != 0) return failed(code);
    text out = {0};
    char head[2] = {'+', kind_of(s.st_mode)};
    add(&out, head, 2);
    add_info(&out, &s);
    return answer(&out);
}

/* Never waits: a pipe without a writer, or a device, isn't opened. */
static int open_file(binx_bytes path, bool follow) {
    place p;
    if (!enter(&p, path)) return -1;
    int fd = openat(p.from, p.rest, O_RDONLY | O_CLOEXEC | O_NONBLOCK | (follow ? 0 : O_NOFOLLOW));
    leave(&p);
    struct stat s;
    if (fd >= 0 && (fstat(fd, &s) != 0 || !S_ISREG(s.st_mode))) {
        close(fd);
        errno = S_ISDIR(s.st_mode) ? EISDIR : EINVAL;
        return -1;
    }
    return fd;
}

binx_result files_read(binx_bytes path, int64_t from, int64_t count) {
    int fd = open_file(path, true);
    if (fd < 0) return binx_none();
    char *data = malloc((size_t)count + 1);
    int64_t have = 0;
    bool ok = data != NULL;
    while (ok && have < count) {
        ssize_t n = pread(fd, data + have, (size_t)(count - have), from + have);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) ok = false;
        if (n <= 0) break;
        have += n;
    }
    close(fd);
    binx_result out = ok ? binx_give(data, (size_t)have) : binx_none();
    free(data);
    return out;
}

/* Why `files_read` gave nothing. */
binx_result files_why(binx_bytes path) {
    int fd = open_file(path, true);
    if (fd < 0) return failed(errno);
    close(fd);
    return failed(EIO);
}

static bool write_all(int fd, const char *data, size_t len, int64_t at) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = pwrite(fd, data + sent, len - sent, at + (int64_t)sent);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return false;
        sent += (size_t)n;
    }
    return true;
}

binx_result files_write(binx_bytes path, binx_bytes data, int64_t at, int64_t mode) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int how = O_WRONLY | O_CLOEXEC | O_NOFOLLOW | (at == 0 ? O_CREAT | O_EXCL : 0);
    int fd = openat(p.from, p.rest, how, (mode_t)mode);
    leave(&p);
    if (fd < 0) return failed(errno);
    int code = write_all(fd, (const char *)data.data, data.len, at) ? 0 : errno;
    if (close(fd) != 0 && code == 0) code = errno;
    return code == 0 ? done() : failed(code);
}

/* ================================================================ copies */

/* `+`, how many bytes the new file has, and 1 when that is all of them. */
static binx_result copied(int64_t bytes, bool all) {
    text out = {0};
    add(&out, "+", 1);
    add_number(&out, (uint64_t)bytes, 10);
    add_number(&out, all, 1);
    return answer(&out);
}

#define SHARE 1      /* the same blocks on the disk, until one of the two changes */
#define KEEP_MODE 2
#define KEEP_TIMES 4
#define KEEP_OWNER 8
#define SYNC 16      /* wait until it's really on the disk */

/* What the new file `out` takes over from `in`. `same`: it has everything. */
static int finish(int in, int out, int64_t how, bool same) {
    struct stat s;
    if (fstat(in, &s) != 0) return errno;
    if (how & KEEP_OWNER && fchown(out, s.st_uid, s.st_gid) != 0) return errno;
    if (!same && how & KEEP_MODE && fchmod(out, s.st_mode & 07777) != 0) return errno;
    if (how & KEEP_TIMES) {
        struct timespec t[2] = {READ_AT(s), CHANGED(s)};
        if (!same && futimens(out, t) != 0) return errno;
    } else if (same && futimens(out, NULL) != 0) {
        return errno;
    }
    if (how & SYNC && fsync(out) != 0) return errno;
    return 0;
}

binx_result files_copy(binx_bytes from, binx_bytes to, int64_t at, int64_t count, int64_t how) {
    int in = open_file(from, true);
    if (in < 0) return failed(errno);
    place p;
    if (!enter(&p, to)) {
        int code = errno;
        close(in);
        return failed(code);
    }
#ifdef __APPLE__
    /* A clone has the permissions of the first one, whatever was asked. */
    if (at == 0 && how & SHARE && how & KEEP_MODE && fclonefileat(in, p.from, p.rest, CLONE_NOFOLLOW) == 0) {
        struct stat s;
        int64_t size = fstat(in, &s) == 0 ? s.st_size : 0;
        int code = 0;
        if ((how & (KEEP_TIMES | KEEP_OWNER | SYNC)) != KEEP_TIMES) {
            int out = openat(p.from, p.rest, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            code = out < 0 ? errno : finish(in, out, how, true);
            if (out >= 0) close(out);
            if (code != 0) unlinkat(p.from, p.rest, 0);
        }
        leave(&p);
        close(in);
        return code == 0 ? copied(size, true) : failed(code);
    }
#endif
    int out = openat(p.from, p.rest, O_WRONLY | O_CLOEXEC | O_NOFOLLOW | (at == 0 ? O_CREAT | O_EXCL : 0),
                     how & KEEP_MODE ? 0600 : 0666);
    if (out < 0) {
        int code = errno;
        leave(&p);
        close(in);
        return failed(code);
    }
    int64_t have = at;
    bool all = false;
    int code = 0;
#ifndef __APPLE__
    if (at == 0 && how & SHARE && ioctl(out, FICLONE, in) == 0) {
        struct stat s;
        have = fstat(out, &s) == 0 ? s.st_size : 0;
        all = true;
    }
    while (!all && have < at + count) {
        off_t a = have, b = have;
        ssize_t n = copy_file_range(in, &a, out, &b, (size_t)(at + count - have), 0);
        if (n < 0 && errno == EINTR) continue;
        /* 0 can be a file of /proc, which has bytes but no size: it's read below. */
        if (n <= 0) break;
        have += n;
    }
#endif
    size_t room = 256 * 1024;
    char *part = NULL;
    while (!all && code == 0 && have < at + count) {
        if (!part && !(part = malloc(room))) {
            code = ENOMEM;
            break;
        }
        size_t want = (size_t)(at + count - have) < room ? (size_t)(at + count - have) : room;
        ssize_t n = pread(in, part, want, have);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) code = errno;
        if (n == 0) all = true;
        if (n > 0) {
            if (!write_all(out, part, (size_t)n, have)) code = errno;
            have += n;
        }
    }
    free(part);
    if (code == 0 && all) code = finish(in, out, how, false);
    close(in);
    if (close(out) != 0 && code == 0) code = errno;

    /* Half a file helps nobody. It's ours: it wasn't there before. */
    if (code != 0) unlinkat(p.from, p.rest, 0);
    leave(&p);
    return code == 0 ? copied(have, all) : failed(code);
}

/* ================================================================ changes */

binx_result files_make_folder(binx_bytes path, int64_t mode) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int code = mkdirat(p.from, p.rest, (mode_t)mode) == 0 ? 0 : errno;
    leave(&p);
    return code == 0 ? done() : failed(code);
}

binx_result files_remove(binx_bytes path, bool folder) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int code = unlinkat(p.from, p.rest, folder ? AT_REMOVEDIR : 0) == 0 ? 0 : errno;
    leave(&p);
    return code == 0 ? done() : failed(code);
}

/* A folder that `files_clear` came through, to know it again on the way back. */
typedef struct {
    dev_t disk;
    ino_t number;
} known_folder;

/* Removes what it can from the folder, up to the first folder in it that has
   something: gives that one's descriptor, or -1 when nothing is left (or `left`,
   which counts down, is 0). */
static int clear_one(DIR *dir, int64_t *left, int *code) {
    int folder = dirfd(dir);
    while (*left > 0) {
        errno = 0;
        struct dirent *e = readdir(dir);
        if (!e) {
            *code = errno;
            return -1;
        }
        const char *n = e->d_name;
        if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) continue;
        bool is_folder = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN) {
            struct stat s;
            is_folder = fstatat(folder, n, &s, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(s.st_mode);
        }
        if (unlinkat(folder, n, is_folder ? AT_REMOVEDIR : 0) == 0) {
            --*left;
            continue;
        }
        if (errno == ENOENT) continue;
        if (is_folder && (errno == ENOTEMPTY || errno == EEXIST)) {
            /* Never through a link that somebody put there meanwhile. */
            int inside = openat(folder, n, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (inside >= 0) return inside;
            if (errno == ENOENT) continue;
        }
        *code = errno;
        return -1;
    }
    return -1;
}

/* Removes what is in a folder, and not the folder: up to `most` things, so that a
   large one takes several calls. `+` and 1 when all is gone, else 0. Only when
   `path` still leads to the folder with these two numbers, on every call: somebody
   could have put a link to another folder there since it was looked at. It holds two
   descriptors, however deep it goes: the way back is `..`, when that is still the
   folder that it came from. There it reads the names again, and finds an empty
   folder where it was. */
binx_result files_clear(binx_bytes path, int64_t most, int64_t disk, int64_t number) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int here = openat(p.from, p.rest, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int code = here < 0 ? errno : 0;
    leave(&p);
    struct stat own;
    if (code == 0 && fstat(here, &own) != 0) code = errno;
    if (code == 0 && ((int64_t)own.st_dev != disk || (int64_t)own.st_ino != number)) code = ESTALE;
    known_folder *above = NULL;
    size_t depth = 0, room = 0;
    int64_t left = most;
    bool all = false;
    while (code == 0 && left > 0 && !all) {
        DIR *dir = fdopendir(here);
        if (!dir) {
            code = errno;
            break;
        }
        int next = clear_one(dir, &left, &code);
        struct stat s;
        if (next >= 0) {
            if (depth == room) {
                room = room * 2 + 64;
                known_folder *moved = realloc(above, room * sizeof *moved);
                if (moved) above = moved;
                else code = ENOMEM;
            }
            if (code == 0 && fstat(dirfd(dir), &s) != 0) code = errno;
            if (code == 0) above[depth++] = (known_folder){s.st_dev, s.st_ino};
        } else if (code == 0 && left > 0) {
            if (depth == 0) {
                all = true;
            } else {
                next = openat(dirfd(dir), "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
                depth--;
                if (next < 0 || fstat(next, &s) != 0) code = errno;
                /* Somebody moved the folder while this was in it. */
                else if (s.st_dev != above[depth].disk || s.st_ino != above[depth].number) code = ENOENT;
            }
        }
        closedir(dir);
        here = next;
    }
    free(above);
    if (here >= 0) close(here);
    if (code != 0) return failed(code);
    char out[2] = {'+', all ? 1 : 0};
    return binx_give(out, 2);
}

/* `keep`: fails with EEXIST when something is at `to`, in one step. */
binx_result files_rename(binx_bytes from, binx_bytes to, bool keep) {
    place a, b;
    if (!enter(&a, from)) return failed(errno);
    if (!enter(&b, to)) {
        int code = errno;
        leave(&a);
        return failed(code);
    }
    int done_ = -1;
    if (keep) {
#ifdef __APPLE__
        done_ = renameatx_np(a.from, a.rest, b.from, b.rest, RENAME_EXCL);
#else
        done_ = (int)syscall(SYS_renameat2, a.from, a.rest, b.from, b.rest, RENAME_NOREPLACE);
#endif
        if (done_ != 0 && (errno == ENOTSUP || errno == EINVAL || errno == ENOSYS)) {
            /* A disk that can't do it in one step: look first. */
            struct stat s;
            if (fstatat(b.from, b.rest, &s, AT_SYMLINK_NOFOLLOW) == 0) {
                errno = EEXIST;
            } else {
                keep = false;
            }
        }
    }
    if (!keep) done_ = renameat(a.from, a.rest, b.from, b.rest);
    int code = done_ == 0 ? 0 : errno;
    leave(&a);
    leave(&b);
    return code == 0 ? done() : failed(code);
}

binx_result files_link(binx_bytes target, binx_bytes path, bool hard) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int code = 0;
    if (hard) {
        place t;
        if (!enter(&t, target)) {
            code = errno;
        } else {
            if (linkat(t.from, t.rest, p.from, p.rest, 0) != 0) code = errno;
            leave(&t);
        }
    } else {
        char *to = memchr(target.data, 0, target.len) ? NULL : malloc(target.len + 1);
        if (!to) {
            code = EINVAL;
        } else {
            memcpy(to, target.data, target.len);
            to[target.len] = 0;
            if (symlinkat(to, p.from, p.rest) != 0) code = errno;
            free(to);
        }
    }
    leave(&p);
    return code == 0 ? done() : failed(code);
}

/* `+` and what the link holds. */
binx_result files_read_link(binx_bytes path) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    char out[LONGEST + 1];
    ssize_t n = readlinkat(p.from, p.rest, out + 1, LONGEST);
    int code = errno;
    leave(&p);
    if (n < 0) return failed(code);
    out[0] = '+';
    return binx_give(out, (size_t)n + 1);
}

/* `+` and the path from `/`, without links and `..`. */
binx_result files_real(binx_bytes path) {
    char *text = memchr(path.data, 0, path.len) ? NULL : malloc(path.len + 1);
    if (!text) return failed(EINVAL);
    memcpy(text, path.data, path.len);
    text[path.len] = 0;
    char *real = realpath(text, NULL);
    int code = errno;
    free(text);
    if (!real) return failed(code);
    struct { char *data; size_t len; } all = {malloc(strlen(real) + 1), strlen(real) + 1};
    if (!all.data) {
        free(real);
        return failed(ENOMEM);
    }
    all.data[0] = '+';
    memcpy(all.data + 1, real, all.len - 1);
    binx_result out = binx_give(all.data, all.len);
    free(all.data);
    free(real);
    return out;
}

static int set_mode(const place *p, mode_t mode, int how) {
    if (fchmodat(p->from, p->rest, mode, how) == 0) return 0;
    if (how == 0 || (errno != ENOTSUP && errno != EOPNOTSUPP)) return -1;

    /* An older Linux can't do it without following: then never for a link. */
    struct stat s;
    if (fstatat(p->from, p->rest, &s, AT_SYMLINK_NOFOLLOW) != 0) return -1;
    if (S_ISLNK(s.st_mode)) {
        errno = ELOOP;
        return -1;
    }
    return fchmodat(p->from, p->rest, mode, 0);
}

/* The answer after a change at `p`, which it leaves. */
static binx_result changed(place *p, bool well) {
    int code = well ? 0 : errno;
    leave(p);
    return code == 0 ? done() : failed(code);
}

/* `follow`, here and below: what a link leads to, and not the link. */
binx_result files_set_mode(binx_bytes path, int64_t mode, bool follow) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    return changed(&p, set_mode(&p, (mode_t)mode, follow ? 0 : AT_SYMLINK_NOFOLLOW) == 0);
}

binx_result files_set_owner(binx_bytes path, int64_t owner, int64_t group, bool follow) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    int how = follow ? 0 : AT_SYMLINK_NOFOLLOW;
    return changed(&p, fchownat(p.from, p.rest, (uid_t)owner, (gid_t)group, how) == 0);
}

/* Nanoseconds since 1970; before it they're negative, and the part below a second isn't. */
static struct timespec moment(int64_t ns) {
    const int64_t second = 1000000000;
    int64_t part = (ns % second + second) % second;
    return (struct timespec){.tv_sec = (time_t)((ns - part) / second), .tv_nsec = (long)part};
}

binx_result files_set_times(binx_bytes path, int64_t changed_at, int64_t read_at, bool follow) {
    place p;
    if (!enter(&p, path)) return failed(errno);
    const struct timespec t[2] = {moment(read_at), moment(changed_at)};
    return changed(&p, utimensat(p.from, p.rest, t, follow ? 0 : AT_SYMLINK_NOFOLLOW) == 0);
}
