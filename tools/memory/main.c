/*
  Looks for mistakes with memory in c/disk.c: calls its functions 200,000 times
  with random paths, short and longer than the system takes, in a folder of its
  own, while a sanitizer watches every byte.

    cc -g -fsanitize=address,undefined -Wall -Wextra -I FOLDER-OF-binx.h \
      tools/memory/main.c c/disk.c -o /tmp/memory && /tmp/memory AN-EMPTY-FOLDER

  binx.h comes with BinX, in its folder runtime/. On a macOS where the sanitizer
  hangs: without -fsanitize, and with DYLD_INSERT_LIBRARIES=/usr/lib/libgmalloc.dylib.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "binx.h"

binx_result files_list(binx_bytes path, binx_bytes prefix, int64_t flags);
binx_result files_info(binx_bytes path, bool follow);
binx_result files_read(binx_bytes path, int64_t from, int64_t count);
binx_result files_why(binx_bytes path);
binx_result files_write(binx_bytes path, binx_bytes data, int64_t at, int64_t mode);
binx_result files_copy(binx_bytes from, binx_bytes to, int64_t at, int64_t count, int64_t how);
binx_result files_make_folder(binx_bytes path, int64_t mode);
binx_result files_remove(binx_bytes path, bool folder);
binx_result files_clear(binx_bytes path, int64_t most);
binx_result files_rename(binx_bytes from, binx_bytes to, bool keep);
binx_result files_link(binx_bytes target, binx_bytes path, bool hard);
binx_result files_read_link(binx_bytes path);
binx_result files_real(binx_bytes path);

/* Every byte of an answer is read, so one that was never written shows. */
static unsigned long sum;
binx_result binx_give(const void *data, size_t len) {
    const unsigned char *d = data;
    for (size_t i = 0; i < len; i++) sum += d[i];
    return (binx_result){(void *)&sum};
}

/* In a piece of memory of exactly its size: one byte too many is seen. */
static binx_bytes text(void) {
    static const char *parts[] = {"a", "b", "c", "..", ".", "", "\xff", "caf\xc3\xa9", "l", "dir"};
    char some[9000];
    size_t len = 0;
    int n = rand() % 6;
    if (rand() % 50 == 0) n = 2000;
    for (int i = 0; i < n && len < 8000; i++) {
        const char *p = parts[rand() % 10];
        /* Never out of the folder, whatever is asked. */
        if (p[0] == '.' && p[1] == '.') p = "d";
        len += (size_t)sprintf(some + len, "%s%s", i ? "/" : "", p);
    }
    if (len > 0 && some[0] == '/') some[0] = 'x';
    if (rand() % 200 == 0 && len > 1) some[len / 2] = 0;
    uint8_t *out = malloc(len ? len : 1);
    memcpy(out, some, len);
    return (binx_bytes){out, len};
}

int main(int count, char **args) {
    if (count != 2 || chdir(args[1]) != 0) return 2;
    srand(7);
    for (int i = 0; i < 200000; i++) {
        binx_bytes a = text(), b = text();
        switch (rand() % 14) {
            case 0: files_list(a, b, rand() % 16); break;
            case 1: files_info(a, rand() % 2); break;
            case 2: files_read(a, rand() % 3, rand() % 5000); break;
            case 3: files_why(a); break;
            case 4: files_write(a, b, rand() % 3 - 1, 0644); break;
            case 5: files_copy(a, b, 0, rand() % 5000, rand() % 16); break;
            case 6: files_remove(a, rand() % 2); break;
            case 7: if (rand() % 20 == 0 && a.len > 0) files_clear(a, rand() % 100); break;
            case 8: files_rename(a, b, rand() % 2); break;
            case 9: files_link(b, a, rand() % 2); break;
            case 10: files_read_link(a); break;
            case 11: files_real(a); break;
            default: files_make_folder(a, 0755);
        }
        free((void *)a.data);
        free((void *)b.data);
    }
    printf("no mistake seen (%lu)\n", sum);
    return 0;
}
