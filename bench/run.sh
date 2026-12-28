#!/bin/sh
# The same work with this package, Go and Rust: three runs each, taking turns, the
# best of each kept. Needs Go, Rust and python3, and about 2 GB of disk for a
# while. BINX=another-binx ./run.sh builds with another compiler.
set -eu
cd "$(dirname "$0")"

binx=${BINX:-binx}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

$binx build speed.bx -o "$dir/speed" >/dev/null
$binx build --unchecked speed.bx -o "$dir/tuned" >/dev/null
(cd go && go build -o "$dir/go" .)
(cd rust && nice cargo build --release --quiet --target-dir "${CARGO_TARGET_DIR:-$dir/target}")
rust=${CARGO_TARGET_DIR:-$dir/target}/release/filesbench
python3 tree.py "$dir/tree" 6000
python3 tree.py "$dir/small" 300
mkdir "$dir/out"

uptime
for turn in 1 2 3; do
  nice "$dir/speed" "$dir/tree" "$dir/small" "$dir/out" >> "$dir/all.txt"
  nice "$dir/tuned" "$dir/tree" "$dir/small" "$dir/out" | sed 's/|files|/|files (tuned)|/' >> "$dir/all.txt"
  nice "$dir/go" "$dir/tree" "$dir/small" "$dir/out" >> "$dir/all.txt"
  nice "$rust" "$dir/tree" "$dir/small" "$dir/out" >> "$dir/all.txt"
done
uptime

python3 - "$dir/all.txt" <<'P'
import sys
best, counts = {}, {}
for line in open(sys.argv[1]):
    what, who, time, count = line.strip().split("|")
    best[what, who] = min(float(time), best.get((what, who), 1e12))
    if count != "0":
        counts.setdefault(what, set()).add(count)
names = list(dict.fromkeys(w for _, w in best))
print("| | " + " | ".join(names) + " |")
print("|---" * (len(names) + 1) + "|")
for what in dict.fromkeys(w for w, _ in best):
    cells = [f"{best[what, n]:.0f}" if (what, n) in best else "" for n in names]
    print(f"| {what} | " + " | ".join(cells) + " |")
    if len(counts.get(what, [])) > 1:
        print(f"!! {what}: not the same answers: {counts[what]}")
P
