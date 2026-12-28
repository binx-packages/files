#!/usr/bin/env python3
"""Makes the tree that the benchmarks walk: python3 bench/tree.py FOLDER 6000

Beside it, FOLDER.txt has the path of every file, and FOLDER-patterns.txt a hundred
patterns.

About 60,000 files in 6,000 folders (the number asked for), like a large project: sources, tests, logs,
build folders, and a .gitignore with 40 lines. Always the same one.
"""
import os
import random
import sys

RULES = """# made by bench/tree.py
*.log
*.tmp
*.o
*.a
*.so
*~
.DS_Store
.env
.env.*
!.env.example
/build
/dist
node_modules/
vendor/
target/
coverage/
.idea/
.vscode/
*.swp
*.class
__pycache__/
*.py[cod]
*.egg-info/
.cache
/public/hot
/public/storage
/storage/*.key
npm-debug.log*
yarn-error.log
**/generated/**
docs/_site
*.min.js
*.map
!important.map
tmp/
[Tt]humbs.db
*.sqlite
*.sqlite-journal
/config/local.*
test-results/
"""
WORDS = "order user invoice city montreal laval quebec route stock pallet price tax report mail queue cache table form login page".split()
ENDS = ["bx"] * 6 + ["md", "json", "html", "css", "js", "txt", "log", "tmp", "o", "map", "png"]


def main():
    top = sys.argv[1]
    r = random.Random(1)
    os.makedirs(os.path.join(top, ".git/info"))
    open(os.path.join(top, ".git/config"), "w").write("[core]\n\trepositoryformatversion = 0\n")
    open(os.path.join(top, ".git/HEAD"), "w").write("ref: refs/heads/main\n")
    os.makedirs(os.path.join(top, ".git/objects"))
    os.makedirs(os.path.join(top, ".git/refs"))
    open(os.path.join(top, ".gitignore"), "w").write(RULES)
    folders = [top]
    while len(folders) < int(sys.argv[2]):
        base = r.choice(folders[-1500:])
        name = r.choice(["node_modules", "build", "target", "tmp", "generated"]) if r.random() < 0.02 else f"{r.choice(WORDS)}{r.randint(1, 99)}"
        path = os.path.join(base, name)
        if path[len(top):].count("/") > 9 or os.path.exists(path):
            continue
        os.mkdir(path)
        folders.append(path)
    names = []
    for path in folders:
        for i in range(r.randint(2, 18)):
            name = os.path.join(path, f"{r.choice(WORDS)}_{r.choice(WORDS)}{i}.{r.choice(ENDS)}")
            names.append(name[len(top) + 1:])
            with open(name, "w") as f:
                f.write("x" * r.randint(0, 200))
    open(top + ".txt", "w").write("\n".join(names) + "\n")
    kinds = ["*.{e}", "**/{a}_*.{e}", "{a}*/**/{b}*", "**/{a}[0-9]*/*_{b}?.{e}", "**/{{{a},{b}}}_*.{e}"]
    with open(top + "-patterns.txt", "w") as f:
        for i in range(100):
            f.write(kinds[i % 5].format(a=r.choice(WORDS), b=r.choice(WORDS), e=r.choice(ENDS)) + "\n")


main()
