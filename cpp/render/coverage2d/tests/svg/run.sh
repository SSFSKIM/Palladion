#!/usr/bin/env bash
# run.sh BIN SUITE WORK: the resvg suite's gradients as our function draws them, against resvg (compare.py has the rule).
# BIN holds pld-n5-svg; SUITE is the suite's paint-servers directory (blob resvg-0.51.0.tar.gz of ci/blobs/c2.json);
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
for side in 600 0; do
  for folder in linearGradient radialGradient stop stop-color stop-opacity; do
    to=$work/$side/$folder
    rm -rf "$to"
    mkdir -p "$to/ours" "$to/resvg"
    "$work/cargo-dump/release/pld-svg-draws" "$side" "$to" "$suite/$folder"/*.svg
    "$work/cargo-judge/release/pld-svg-judge" "$side" "$to/resvg" "$suite/$folder"/*.svg
    find "$to" -name '*.draws' -print0 | xargs -0 "$bin/pld-n5-svg" "$to/ours"
  done
done
python3 "$here/compare.py" "$work" "$suite" >"$work/results.txt" && status=0 || status=$?
grep -A5 FAILED "$work/results.txt" || true
tail -7 "$work/results.txt"
exit $status
