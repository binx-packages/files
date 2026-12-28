# files

Many files at once, for [BinX](https://binx-lang.org): find them, match their names, copy and move whole folders, follow `.gitignore`, compare. If you know Symfony's `Finder` or Laravel's `File`, you know most of this package.

```binx
import files

for file in files.find("src").name("*.bx").exclude("vendor").all() {
  print(file.path)
}

let photos = files.glob("public/**/*.\{jpg,png}")     // the paths that match
files.copy("public", "backup/public")                // a whole folder
files.move("draft", "done")
files.clean_folder("storage/cache")
print(files.size("storage/logs"))                    // bytes, with all that is in it

files.write("config.json", text)                     // whole, or not at all
let mine = files.gitignore(".").ignores("app.log")   // what git would say
```

- **Fast**: 60,000 files in about 0.2 seconds, and less on several cores.
- **`.gitignore` as git reads it**: checked against git's own answers for thousands of random trees.
- **Careful**: it never goes in circles through links, a copy never leaves half a file, a move never replaces anything unless you say so.
- **Any name, any depth**: names that aren't UTF-8, and paths longer than the system takes.
- **Patterns without a disk**: `matches`, `pattern`, `patterns` and `rules` work on any text.

## Installing

```sh
binx add github.com/binx-packages/files
binx allow files
```

The package asks for two permissions: `files`, and `c`. BinX's own `fs` reads and writes files, and can't yet say what a name is (a file, a folder, a link), when it changed, or what its permissions are. 900 lines of C ask the system for that, in `c/disk.c`.

## Contents

- [Finding](#finding)
- [What was found](#what-was-found)
- [Globs](#globs)
- [Patterns](#patterns)
- [.gitignore](#gitignore)
- [Copying](#copying)
- [Moving](#moving)
- [Removing](#removing)
- [Writing](#writing)
- [One file](#one-file)
- [Sizes and comparisons](#sizes-and-comparisons)
- [Names of files](#names-of-files)
- [Compared with Go, Rust and PHP](#compared-with-go-rust-and-php)
- [Speed](#speed)
- [How it works](#how-it-works)
- [Limits](#limits)
- [Tests](#tests)

## Finding

`files.find(folder)` looks in a folder and in all that is in it. Each setting gives a new search, so one can be kept and used many times. Nothing is read until the last call.

```binx
let recent = files.find("storage/invoices")
  .files()
  .name("*.pdf")
  .at_least(10_000)
  .changed_after(time.now().add_days(-7))
  .sort("changed")
  .all()
```

Short ones, without the hidden files, as in Laravel:

| | |
|---|---|
| `files.files(folder)` | The files right in the folder |
| `files.all_files(folder)` | Those in its folders too |
| `files.folders(folder)`, `files.all_folders(folder)` | The same for folders |

**What to look for**

| | |
|---|---|
| `.files()`, `.folders()`, `.links()` | Only these |
| `.name("*.bx")` | The name matches. More than one: one of them does |
| `.not_name("*.min.js")` | And none of these |
| `.path("src/**/*.bx")`, `.not_path(...)` | The path inside the folder matches, or doesn't |
| `.type("php")`, `.not_type("image")` | The files of a language or a format: 233 of them, and your editor lists them |
| `.any_case()` | Patterns don't look at capitals |
| `.at_least(bytes)`, `.at_most(bytes)` | The size of a file |
| `.changed_after(t)`, `.changed_before(t)` | The date |
| `.contains(text)`, `.not_contains(text)` | What is in the file |
| `.filter(fn(e) => ...)` | Your own question |

**Where to look**

| | |
|---|---|
| `files.find_in(folders)` | In several, one after the other |
| `.exclude("vendor")` | Not in the folders of this name. `"public/build"` is the one at that place |
| `.skip(fn(e) => ...)` | Leaves out what your function says, and a folder with all that is in it |
| `.max_depth(1)`, `.min_depth(2)` | 1 is what is right in the folder |
| `.hidden()` | Names that start with a dot too |
| `.follow_links()` | Goes where links lead, into each folder once |
| `.follow_every_link()` | Goes there each time that a link leads there |
| `.same_disk()` | Not into folders where another disk is |
| `.with_start()` | The folder itself is in the answer too |

**`.gitignore`**: `.gitignore()`, `.gitignore_of(home)`, `.ignore(lines)`, `.ignore_file(name)`, `.ignore_from(path)`, `.largest_ignore_file(bytes)`. They are [below](#gitignore).

**In which order, and how**

| | |
|---|---|
| `.sort("name")` | Byte by byte. The default |
| `.sort("natural")` | As people count: `photo2` before `photo10` |
| `.sort("size")`, `"changed"`, `"extension"` | The smallest and the oldest first |
| `.sort("unsorted")` | As the disk gives them |
| `.sort_with(fn(a, b) => ...)` | Your own: whether `a` comes before `b` |
| `.reversed()` | The other way round |
| `.contents_first()` | A folder comes after what is in it |
| `.take(10)` | Stops after so many |
| `.skip_problems()` | Leaves out what can't be read |
| `.cores(8)` | Looks into so many folders at the same time |

**The answer**

| | |
|---|---|
| `.all()` | A list of [entries](#what-was-found) |
| `.paths()` | Only the paths |
| `.first()` | One, or `none` |
| `.count()` | How many |
| `.found()` | The entries, and `problems`: what couldn't be read, and why |
| `.weigh()`, `.equal_files()` | See [sizes](#sizes-and-comparisons) |
| `.remove()` | Removes them, see [removing](#removing) |
| `.each(fn(e) -> files.Step! { ... })` | Calls your function with each |
| `.walk()` | One at a time |

When something can't be read, as a folder that is closed to you, `all` and the others fail. `skip_problems` leaves it out, and `found` gives both. A file that goes away while the search runs is no problem: it isn't there.

`each` and `walk` need little memory, however many files there are, and can turn away from a folder on the way:

```binx
files.find(".").each(fn(e) -> files.Step! {
  if e.name() == "node_modules" {
    return files.SkipFolder
  }
  print(e.path)
  files.GoOn                       // or files.Stop
})

var walk = files.find(".").walk()
while true {
  walk.next()
  match walk.entry {
    some(e) -> print(e.path)
    none -> break
  }
}
```

`walk.skip_folder()` doesn't go into the last one, `walk.skip_rest()` leaves the folder that it's in, and `walk.problems` has what couldn't be read so far. Sizes, dates, extensions and your own order are sorted in each folder there, and in `all` over everything.

## What was found

| | |
|---|---|
| `e.path` | As you asked for it: `"src/a/main.bx"` when it was `find("src")` |
| `e.relative()` | Inside the folder: `"a/main.bx"` |
| `e.name()`, `e.extension()`, `e.folder()` | `"main.bx"`, `"bx"`, `"src/a"` |
| `e.kind` | `files.File`, `files.Folder`, `files.Link` or `files.Other` (a pipe, a device) |
| `e.is_file()`, `e.is_folder()`, `e.is_link` | `is_link`: a link that was followed |
| `e.depth` | 1: right in the folder |
| `e.size()`, `e.info()` | [All that is known of it](#one-file) |
| `e.read()`, `e.read_bytes()`, `e.contains(text)` | What is in it |
| `e.raw()` | The path as bytes |

A name on a disk doesn't have to be text. When it isn't UTF-8, `path` has a `�` in it, for people, and `raw()` has the real one. `read`, `size` and the other methods of an entry use the real one, and so do copies.

## Globs

```binx
files.glob("public/**/*.\{jpg,png}")        // paths, in order
files.glob("app/*/")                       // only folders
```

A star doesn't match a name that starts with a dot, as in a shell. Ask for those with `".*"`, or say it with `files.glob_with(pattern, files.Matching())`. A pattern that finds nothing gives an empty list, and folders that can't be read are left out. Links are gone through, except by a pattern with `**`.

## Patterns

These work on text, without looking at any disk.

| | |
|---|---|
| `*` | Any letters of a name, or none. Not `/` |
| `?` | One letter: `é` is one |
| `**/` | Any folders, or none: `**/*.bx` is every one, however deep |
| `/**` at the end | All that is in it, and not the folder itself |
| `[abc]`, `[a-z]`, `[!a-z]` | One of these letters, or none of them |
| `{jpg,png}` | One or the other, with patterns in them if you like |
| `\*` | The star itself |

In a text of BinX, a `{` is written `\{`, and a `\` is `\\`.

```binx
files.matches("src/**/*.bx", "src/a/b.bx")             // true

let page = files.pattern("pages/*.\{html,md}")          // kept, for many paths
page.matches("pages/laval.md")

let routes = files.patterns(["*.bx", "docs/**", "*.md"])
routes.matches("docs/a.md")                            // one of them
routes.which("docs/a.md")                              // [1]: their places in the list
```

Many patterns are read at once: a hundred take about three times as long as one. `could_be_in(folder)` says whether something in that folder could match. `is_plain()` says whether a pattern has no star or other sign in it. `files.escape("a*b")` makes a pattern that finds only that text. A text that isn't a pattern, as `[a`, fails with `Invalid`, and says why.

`pattern_with`, `patterns_with` and `glob_with` take the settings:

| `files.Matching(...)` | Default | |
|---|---|---|
| `any_case` | `false` | `readme*` is also `README.md`, and `é` is also `É` |
| `star_crosses_folders` | `false` | `*` and `?` match a `/` too |
| `hidden_by_name` | `false` | A star doesn't start a name with a dot |
| `braces` | `true` | `{a,b}` means one or the other |
| `escapes` | `true` | `\*` means the star itself |
| `longest` | `10_000` | A pattern can have so many bytes |
| `table` | `65_536` | The most memory for one table, in numbers of 8 bytes. With less, matching is slower and just as right |

## .gitignore

In a search:

```binx
let mine = files.find(".").gitignore().files().paths()
```

That leaves out what git would: the `.gitignore` files in each folder and in those above, up to the top of the repository, `.git/info/exclude`, and the folder `.git`. A repository inside another one has its own rules. It works outside a repository too, with the files from that folder down.

| | |
|---|---|
| `.gitignore_of(home)` | And what somebody ignores in all their repositories. `home` is their folder: `env.get("HOME") ?? ""` |
| `.ignore_file(".dockerignore")` | Files of this name have rules too, in any folder |
| `.ignore_from("path/to/rules")` | One file with rules, for the whole search |
| `.ignore("*.log\n!keep.log")` | Lines that go before all the files |
| `.largest_ignore_file(bytes)` | A larger one fails: 1 MB if you don't say |

Hidden files are left out by a search anyway. `.hidden().gitignore()` is what git itself sees.

One path at a time:

```binx
let git = files.gitignore(".")
if git.ignores("logs/app.log") {
  let why = git.why("logs/app.log") ?? panic("no rule")
  print("{why.file}, line {why.line}: {why.rule}")     // ./.gitignore, line 3: *.log
}
```

A path that ends with `/` is a folder, and so is one that is a folder on the disk. `files.gitignore_of(folder, home)` is the one with somebody's own rules. For a whole tree, a search is much quicker.

Without a disk, from a text:

```binx
let rules = files.rules("*.log\n!keep.log\n/build/")
rules.ignores("a/b.log")          // true
rules.ignores("build/x")          // true: it's in a folder that is ignored
rules.why("keep.log")             // the rule, with `line` and `text`, or none
```

## Copying

```binx
let done = files.copy("public", "backup/public")
print("{done.files} files, {done.bytes} bytes")
```

`to` is the new folder itself, and the folders above it are made when they're missing. Hidden files are copied too. Files that are there already are replaced, each in one step: whoever reads one finds the old one or the new one. Permissions, dates and links stay as they were. On a disk that can share blocks (APFS, Btrfs, XFS), a copy takes no room until one of the two changes.

`files.copying(from, to)` has the settings, and `run()` does it:

```binx
let done = files.copying("photos", "/mnt/backup/photos")
  .existing("older")
  .counted()
  .progress(fn(p) {
    print("{p.percent()} % {p.path}")
    true                                   // false stops the copy
  })
  .run()
```

| | |
|---|---|
| `.existing("replace")` | A file that is there: `"replace"`, `"skip"`, `"older"` (only when it's older) or `"fail"` |
| `.existing_folder("merge")` | A folder that is there: `"merge"`, `"clear"` (it's emptied first), `"leave-alone"` or `"refuse"` |
| `.links("keep")` | `"keep"`, `"follow"` (what they lead to is copied) or `"leave-out"` |
| `.without_permissions()`, `.without_times()` | The new files are as any new file |
| `.with_owner()` | The same user and group: for an administrator |
| `.synced()` | Waits until each file is really on the disk |
| `.without_sharing()` | Copies every byte, also where the disk could share them |
| `.progress(fn(p) => ...)` | After each file, and each 4 MB of a large one |
| `.counted()` | Counts first, so that `total_files`, `total_bytes` and `percent()` are known |
| `.renamed(fn(path) => ...)` | Another place for each: your function gets the path inside the folder |
| `.skip_problems()` | Goes on after a file that can't be copied |
| `.cores(8)` | So many files at the same time |

The answer has `files`, `folders`, `links`, `bytes`, `skipped`, `others` (pipes and devices, which aren't copied), `stopped`, `renamed` and `problems`.

**A part of a folder**: a search says what to copy, and each file goes to the same place under the new folder.

```binx
let sources = files.find(".").gitignore().type("binx")
files.copying_found(sources, "/tmp/sources").run()
```

A folder can't be copied into itself. A copy that fails halfway leaves the files that were finished, and no half of one.

## Moving

```binx
files.move("draft", "done")
```

On the same disk it's one step, however much is in it, and `renamed` is `true`. To another disk, each file is copied, then removed from the old place. `move` fails when there is something at the new place.

`files.moving(from, to)` has the settings of `copying`, and with it a folder that is there gets the new files beside its own. `files.moving_found(search, to)` moves what a search finds. A move doesn't follow links: what they lead to belongs somewhere else.

## Removing

```binx
files.remove("old")                    // a file, a link, or a folder with everything in it
files.clean_folder("storage/cache")    // what is in it, and not the folder
let n = files.find("tmp").files().changed_before(time.now().add_days(-30)).remove()
```

A link is removed, and never what it leads to, even when somebody puts one in the way while it runs. `remove` of a search says how many went. A folder only goes when nothing is left in it.

## Writing

`files.write(path, text)` and `files.write_bytes(path, data)` write the whole file or nothing. The text goes to a new file beside it, down to the disk, and that one takes the name in one step. Whoever reads finds the old file or the new one, also after a power cut. A file that was there keeps its permissions, and a link stays a link.

```binx
files.write_with("key.pem", key, files.Writing(permissions: "600"))

files.write_parts("export.csv", files.Writing(), fn(f) -> ! {
  for order in orders {
    f.write_line(order)
  }
})
```

When your function fails, the old file is still there.

| `files.Writing(...)` | Default | |
|---|---|---|
| `sync` | `true` | Waits for the disk: some milliseconds. `false` is quicker, and a power cut can bring back the old file, or an empty one |
| `permissions` | `""` | `"600"` or `"rw-------"`. `""`: those of the old file |
| `only_new` | `false` | Fails with `Conflict` when there is a file |

For a log or a file that doesn't matter, `fs.write` is quicker.

## One file

```binx
let i = files.info("photo.jpg")
print("{i.size} bytes, {i.changed().format("YYYY-MM-DD")}, {i.permissions()}")   // 48213 bytes, 2026-12-01, rw-r--r--
```

| | |
|---|---|
| `i.kind`, `i.size`, `i.disk_size` | `disk_size` is what it takes on the disk |
| `i.changed()`, `i.read()` | Dates, and in nanoseconds since 1970: `changed_ns`, `read_ns` |
| `i.permissions()`, `i.permission_digits()` | `"rw-r--r--"`, `"644"` |
| `i.owner`, `i.group` | Numbers |
| `i.links` | How many names this file has |
| `i.same_file(other)` | Whether both are the same file |

`info` is about what a link leads to, and `files.link_info(path)` about the link.

| | |
|---|---|
| `files.is_file(path)`, `is_folder`, `is_link` | |
| `files.touch(path)` | Makes an empty file, or gives the one that is there today's date |
| `files.set_changed(path, t)`, `set_permissions(path, "644")`, `set_owner(path, user, group)` | |
| `files.link(target, path)`, `hard_link(target, path)`, `read_link(path)` | |
| `files.real_path(path)` | From `/`, without links and `..` |

## Sizes and comparisons

```binx
files.size("storage")                       // bytes
let w = files.weigh("storage")              // w.bytes, w.disk_bytes, w.files, w.folders, w.links

files.same("a.jpg", "b.jpg")                // the same bytes?
let d = files.compare("public", "backup")   // d.is_same(), d.only_left, d.only_right, d.changed

for group in files.equal_files("photos") {  // the largest first
  print("{group.files.len()} times {group.size} bytes: {group.files[0].path}")
}
```

`compare` reads every byte. `files.compare_with(search, other_search, "dates")` looks at sizes and dates only, or at `"sizes"`, and takes two searches, to leave out what doesn't matter. `equal_files` reads only files of the same size. `group.wasted()` is how many bytes are there more than once.

## Names of files

These look at the text alone.

| | |
|---|---|
| `files.name("a/b.tar.gz")` | `"b.tar.gz"` |
| `files.stem("a/b.tar.gz")`, `files.extension("a/b.tar.gz")` | `"b.tar"`, `"gz"` |
| `files.folder("a/b.txt")` | `"a"` |
| `files.with_extension("a/b.jpg", "png")` | `"a/b.png"` |
| `files.join(["a", "b/", "c.txt"])` | `"a/b/c.txt"` |
| `files.clean("a//b/../c")` | `"a/c"` |
| `files.relative("a/b", "a/c/d")` | `"../c/d"`: from the first folder to the second path |
| `files.is_in("uploads/x", "uploads")` | `true`, and `false` for `"uploads/../x"` |

## Compared with Go, Rust and PHP

Rust has a package for each part, Go several, and Laravel and Symfony share the work. A name in a cell is the package that does it.

| | files | Rust | Go | PHP |
|---|---|---|---|---|
| Walk a tree, skip a folder, limits of depth | yes | walkdir, ignore | `WalkDir`, depth by hand | Finder |
| Contents first, stay on one disk | yes | walkdir | no | no |
| Follow links, never in circles | yes | walkdir, ignore | no | follows, no check |
| Problems beside the files | yes | walkdir, ignore | in your function | left out, or it stops |
| Search on several cores | yes, in order | ignore, in no order | no | no |
| By size, date, text inside | yes | size in ignore | no | Finder |
| By type of file | 233 types | ignore | no | no |
| Sort by name, size, date; as people count | yes | your own function | name | Finder |
| `**`, `{a,b}`, `[a-z]` | yes | globset | doublestar | Finder, for the name |
| Many patterns at once, and which | yes | globset | no | no |
| `.gitignore` in every folder, and above | yes | ignore | one file: go-gitignore | Finder |
| `.git/info/exclude`, somebody's own rules | yes | ignore | no | no |
| Which line ignores a path | yes | ignore | go-gitignore | no |
| Copy and move a folder | yes | fs_extra | otiai10/copy, only copies | Laravel |
| Progress | yes | fs_extra | no | no |
| Skip, replace, only newer | yes | skip or replace | your own function | no |
| A replaced file is never half written | yes | no | no | no |
| Copies that share the disk's blocks | yes | fs_extra | otiai10/copy, on Linux | no |
| Copy on several cores | yes | no | otiai10/copy | no |
| Write whole or not at all | yes | other packages | other packages | `File::replace` |
| Compare folders, find equal files | yes | other packages | other packages | no |
| Names that aren't UTF-8 | yes | yes | yes | yes |
| Your function called on several cores | no | ignore | no | no |
| Copy from files inside the program | no | no | otiai10/copy | no |
| Set the permissions of all that is copied | no | no | otiai10/copy | no |
| Windows | no | yes | yes | yes |

If you come from there:

| There | Here |
|---|---|
| `Finder::create()->files()->in("src")->name("*.php")` | `files.find("src").files().name("*.php")` |
| `->depth("< 3")`, `->size("> 10K")`, `->date("since yesterday")` | `.max_depth(3)`, `.at_least(10_001)`, `.changed_after(t)` |
| `->ignoreDotFiles(false)`, `->ignoreVCSIgnored(true)` | `.hidden()`, `.gitignore()` |
| `->sortByName(true)`, `->sortBySize()`, `->reverseSorting()` | `.sort("natural")`, `.sort("size")`, `.reversed()` |
| `->contains("/regex/")` | `.contains(text)` is for text: use `.filter` for a regex |
| `->ignoreUnreadableDirs()` | `.skip_problems()` |
| `File::allFiles`, `files`, `directories`, `allDirectories` | `files.all_files`, `files`, `folders`, `all_folders` |
| `File::copyDirectory`, `moveDirectory`, `deleteDirectory`, `cleanDirectory` | `files.copy`, `move`, `remove`, `clean_folder` |
| `File::replace`, `File::hasSameHash`, `File::lastModified` | `files.write`, `files.same`, `files.info(path).changed()` |
| `WalkDir::new(p).min_depth(1).sort_by_file_name()` | `files.find(p).hidden()` |
| `it.skip_current_dir()`, `fs.SkipDir`, `fs.SkipAll` | `walk.skip_folder()`, `files.SkipFolder`, `files.Stop` |
| `WalkBuilder::new(p).threads(8).build_parallel()` | `files.find(p).gitignore().cores(8)` |
| `GlobSetBuilder`, `set.matches(path)` | `files.patterns(list)`, `.which(path)` |
| `doublestar.Match(p, path)`, `doublestar.FilepathGlob(p)` | `files.matches(p, path)`, `files.glob(p)` |
| `ignore.CompileIgnoreFile`, `MatchesPathHow` | `files.gitignore(folder)` or `files.rules(text)`, `.why(path)` |
| `copy.Copy(a, b, copy.Options{Skip: ...})` | `files.copying_found(files.find(a).hidden().skip(...), b).run()` |
| `dir::copy_with_progress(a, b, &options, f)` | `files.copying(a, b).progress(f).run()` |

One difference in patterns: `a/**` is what is in `a`, and not `a`. In doublestar it's `a` too, and globset agrees with this package.

## Speed

On an Apple M1 with macOS, and files that the system still had in memory. "Tuned" is `binx build --unchecked`. Three runs of each, taking turns, the best one kept: `bench/run.sh`. Other programs were running (a load of 6 to 8, on 8 cores), so expect a tenth more or less. The tree has 65,918 files and folders, and the one that is copied and removed has 300 folders and about 3,000 files.

| | files | files (tuned) | Go | Rust |
|---|---|---|---|---|
| walk (ms) | 183 | 183 | - | 166 |
| walk, in order of name (ms) | 184 | 183 | 208 | 175 |
| walk with .gitignore (ms) | 180 | 181 | - | 217 |
| walk with .gitignore, 8 cores (ms) | 79 | 76 | - | 71 |
| glob `**/*.bx` (ms) | 198 | 199 | 372 | 177 |
| size of a folder (ms) | 248 | 243 | 380 | 272 |
| size of a folder, 8 cores (ms) | 89 | 85 | - | - |
| one pattern (ns a path) | 118 | 115 | 419 | 114 |
| 100 patterns at once (ns a path) | 376 | 392 | 22,643 | 992 |
| a .gitignore of 38 rules (ns a path) | 500 | 538 | 67,143 | 1,242 |
| copy a folder (ms) | 527 | 502 | 492 | 526 |
| remove a folder (ms) | 193 | 197 | 208 | 176 |

The others: `WalkDir`, doublestar 4.10.9, go-gitignore and otiai10/copy 1.14.1 with Go 1.25.4; walkdir 2.5.1, ignore 0.4.35, globset 0.4.22, glob 0.3.4 and fs_extra 1.3.0 with Rust 1.100.1. A `-` is what that language has no usual package for, or what wasn't measured. All of them found the same files.

- **Where Rust is quicker**: a plain walk by about a tenth, and its `glob` too. Nearly all the time there is the system reading folders.
- **`.gitignore`, sizes and many patterns** are quicker here. On macOS the sizes of a whole folder come with its names, in one question to the system. On Linux it asks for each file, as the others do.
- **Copying** is as quick as Go and Rust: it's the disk that works. fs_extra doesn't keep the dates, and the two others do.
- Several cores help until three or four: 176 ms with one, 105 with two, 78 with four, 82 with eight. More of them wait for the same disk.
- Tuned gains next to nothing: the time isn't in checks.

## How it works

- A folder is read in one call, with the kind of each name, so a file costs nothing more until you ask for its size. The walk keeps the folders above it, and no open file.
- A pattern becomes a table, with a row for each place in the pattern: a path is read once, a byte at a time, and never goes back. That's why no pattern is slow, whoever wrote it. When a table would be too large, the same steps are done without one.
- On several cores, one process hands out folders and puts the answers in order. The others read them.
- A copy goes to a new name when there is a file, and takes its name at the end.

## Limits

- **macOS and Linux.** Not Windows.
- **It doesn't watch files** (`notify` in Rust, `fsnotify` in Go). That waits for BinX itself.
- **Files that git already has** count as ignored when a rule matches them, though git goes on keeping them. The package reads the rules and not git's index, as `git check-ignore --no-index`.
- `.gitignore` in a second working tree (`git worktree`) doesn't see `.git/info/exclude`, and settings that git takes from `[include]` files aren't read.
- **`follow_links` can miss a path**: a folder with two ways in is shown by the first one. `follow_every_link` shows both, and with many links to each other that can be more than there is time for.
- **Very deep folders take time.** For each step down, the system goes through all the folders above again: 1,500 folders, one in the other, take about 2 seconds. `.gitignore` needs a path that the system can give (1,024 bytes on macOS, 4,096 on Linux).
- **Copies leave out** pipes, sockets and devices, and what some systems keep beside a file (extended attributes, access lists, the holes of a file), except where the disk shares the blocks. Two names of one file (hard links) become two files.
- **Moves to another disk aren't one step.** When one stops halfway, each file is whole in one of the two places, or in both.
- `cores` helps with many folders on a quick disk. With `take`, `follow_links`, `each` or `walk`, one process does it.
- **Capitals**: `any_case` knows the letters of Unicode that are one for one. `ß` isn't `SS`. In `.gitignore`, only a to z, as git does.
- **The C code isn't recorded** by BinX's [record of what packages reach](https://github.com/binx-lang/compiler/blob/main/docs/packages.md), which sees `fs` and not C.

## Tests

`./test.sh` runs the tests and requires every line of the package to run. Some of what they do:

- **git**: 1,000 random trees with random `.gitignore` files, and what `git check-ignore` says about 13,714 paths in them, with and without tables, and some of the trees on a real disk. `tools/git` makes more: 6,000 trees gave the same answers too.
- **doublestar and globset**: 15,263 patterns and paths where both say the same. `tools/globs` made 620,000 for a longer run. Where these two differ, `tests/patterns_test.bx` says which answer is this package's.
- **Trees that go wrong**: links in circles, closed folders, files that vanish while they're looked at, names that aren't text, 250 folders one in the other, a full move from one disk to another.
- **Patterns written to be slow**, and random ones.

## License

[Apache License, Version 2.0](LICENSE). [NOTICE](NOTICE) names what was made from the work of others.
