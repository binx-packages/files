#!/usr/bin/env python3
"""Writes finding/types.bx from ripgrep's list of file types.

    python3 tools/types/make.py path/to/ignore/src/default_types.rs > finding/types.bx

The list is in the crate `ignore` (Unlicense or MIT: see NOTICE). What is added
here is at the top.
"""
import re
import sys

OWN = [(["binx"], ["*.bx", "binx.json", "binx.lock"]), (["blade"], ["*.blade.php"])]

WORDS = {"c++": "CPlusPlus", "f#": "FSharp"}


def case(text):
    if text in WORDS:
        return WORDS[text]
    out = "".join(p[:1].upper() + p[1:] for p in re.split(r"[^a-z0-9]+", text))
    return out if out[0].isalpha() else "Type" + out


def quoted(text):
    return '"' + text.replace("\\", "\\\\").replace("{", "\\{").replace("}", "\\}").replace('"', '\\"') + '"'


source = open(sys.argv[1]).read()
source = source[source.index("DEFAULT_TYPES: &["):source.index("\n];")]
source = re.sub(r"//.*", "", source)
types = dict((names[0], (names, globs)) for names, globs in OWN)
for names, globs in re.findall(r"\(&\[(.*?)\],\s*&\[(.*?)\]\)", source.split("= &[", 1)[1], re.S):
    names = re.findall(r'"((?:[^"\\]|\\.)*)"', names)
    types[names[0]] = (names, re.findall(r'"((?:[^"\\]|\\.)*)"', globs))

print("""/*
  types: which names the files of a language or a format have.

  Written by tools/types/make.py from the list of ripgrep: don't change it by
  hand. To add one, see CONTRIBUTING.md.
*/

enum FileType {""")
rows = sorted((name, globs) for names, globs in types.values() for name in names)
for name, _ in rows:
    print(f'  {case(name)} = "{name}"')
print("""}

// The patterns for the names of its files.
fn names(type_: FileType) -> List[String] {
  match type_ {""")
for name, globs in rows:
    print(f"    {case(name)} -> [{', '.join(quoted(g) for g in globs)}]")
print("  }\n}")
