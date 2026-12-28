# Contributing to files

Thanks for helping! files is BinX's package for many files at once: finding them, `.gitignore`, copying and moving whole folders, writing without half a file, comparing.

## Reporting a problem or an idea

Questions and open-ended ideas go to the [discussions board](https://github.com/orgs/binx-lang/discussions), shared by every BinX repository. For a bug or a concrete change, use the issue forms: they ask for what's needed to act on it (the names of the files, the pattern or the `.gitignore`, what you expected, your system and disk, `binx --version`). Search the issues first; it may already be there. A security problem (files touched outside the folder that was given, a crash or a hang on hostile names) goes to GitHub's private [Report a vulnerability](https://github.com/binx-packages/files/security/advisories/new) form, never a public issue.

## Pull requests

Every change comes with a test, and `./test.sh` passes: it runs the tests and requires every line of the package to run. Format with `binx fmt`, and say what changed in the README.

One rule comes before all others: **never lose a file**. When something isn't sure (the new place is inside the old one, two names are the same file, a copy fails halfway), the package stops and leaves what was there.

- A change to `c/disk.c` runs on macOS and on Linux, and through `tools/memory`.
- A change that touches speed comes with the numbers of `bench/run.sh` before and after.

`finding/types.bx` is written by `tools/types/make.py`. Don't edit it by hand: to add a type of file that ripgrep doesn't have, add it to `OWN` in that program.

What a pattern means and how a line of `.gitignore` is read are in the package [glob](https://github.com/binx-packages/glob), and so are their tests. Here is what needs a disk: which files with rules count for a folder.

For anything bigger than a fix, open an issue first. One pull request per change.

Everything else (how to behave, what makes a good change) is in the [BinX contributing guide](https://github.com/binx-lang/compiler/blob/main/CONTRIBUTING.md).

## License of contributions

This repository is licensed under the [Apache License, Version 2.0](LICENSE). By sending a pull request, you agree that your contribution is licensed the same way (section 5 of the license), including its patent grant. Only send code you wrote yourself, or code whose license allows it.
