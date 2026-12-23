#!/usr/bin/env bash
# run.sh BIN SUITE WORK: the resvg suite's gradients, clips, masks, groups and plain filters as our function draws them,
# against resvg (compare.py has the rule and the folders).
# BIN holds pld-n5-svg; SUITE is the suite's tests/tests directory (blob resvg-0.51.0.tar.gz of ci/blobs/c2.json);
# WORK gets the pictures and results.txt. From the repository's root, inside tools/env.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
bin=$(realpath "$1") suite=$(realpath "$2")
mkdir -p "$3"
work=$(realpath "$3")
PATH=$PATH:$HOME/.cargo/bin
for p in dump judge; do
  CARGO_TARGET_DIR=$work/cargo-$p cargo build --quiet --release --locked --manifest-path "$here/$p/Cargo.toml"
done
folders=$(python3 -c 'import sys; sys.path.insert(0, sys.argv[1]); import compare; print(*compare.FOLDERS)' "$here")
for side in 600 0; do
  for folder in $folders; do
    to=$work/$side/$folder
    rm -rf "$to"
    mkdir -p "$to/ours" "$to/resvg"
    "$work/cargo-dump/release/pld-svg-draws" "$side" "$to" "$suite/$folder"/*.svg
    "$work/cargo-judge/release/pld-svg-judge" "$side" "$to/resvg" "$suite/$folder"/*.svg
    find "$to" -name '*.draws' -print0 | xargs -0 "$bin/pld-n5-svg" "$to/ours" || true  # a missing picture fails there
  done
done
python3 "$here/compare.py" "$work" "$suite" >"$work/results.txt" && status=0 || status=$?
grep -A5 FAILED "$work/results.txt" || true
tail -27 "$work/results.txt"
exit $status
