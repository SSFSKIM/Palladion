#!/bin/bash
# The import on real files: compare/check.sh ILLUSTRATIONS.tar.gz RESVG.tar.gz OUT
#
# Reads S2's 880 illustrations and resvg 0.51.0's own suite (blobs of ci/blobs/c2.json), writes each back to plain
# SVG, compares its picture with the original's as the unpatched resvg draws both, does the same with each file in
# the renderer's own terms (src/svg/lower.rs; refused.txt lists the files they can't say), and reads the illustrations
# a second time to hold every node and use to its place (tests/svg_set.rs). OUT gets the results, and the hashes of
# what was listed and written, which must be equal on every host; nothing of the files themselves.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
illustrations=$(realpath "$1") resvg=$(realpath "$2")
mkdir -p "$3"
out=$(realpath "$3")
work=$(mktemp -d "${TMPDIR:-/tmp}/pld-svg.XXXXXX")
trap 'rm -rf "$work"' EXIT
fonts=$work/fonts
target=${CARGO_TARGET_DIR:-$here/target}
PATH=$PATH:$HOME/.cargo/bin

mkdir -p "$fonts" "$work/svg" "$work/written"
cp "$here"/fonts/*.ttf "$here"/../palladion_typeset/fonts/*.[ot]tf "$fonts"
tar -xzf "$illustrations" -C "$work/svg"
tar -xzf "$resvg" -C "$work" resvg-0.51.0/crates/resvg/tests/tests
mv "$work/resvg-0.51.0/crates/resvg/tests/tests" "$work/svg/suite"

cd "$here"
export CARGO_TARGET_DIR=$target
cargo build --quiet --release --locked
CARGO_TARGET_DIR=$target/compare cargo build --quiet --release --locked --manifest-path compare/Cargo.toml

"$target/release/pld-vector" svg --fonts "$fonts" --write "$work/written" "$work/svg" | sed "s|$work/svg/||" >"$work/written/imports.txt"
(cd "$work/written" && find . -type f | LC_ALL=C sort | xargs shasum -a 256) >"$out/written.sha256"
status=0
"$target/compare/release/pld-svg-compare" "$fonts" compare/known.tsv "$work/written" "$work/svg" | tee "$out/pictures.txt" || status=1

mkdir "$work/lowered"
"$target/release/pld-vector" svg --fonts "$fonts" --lower --write "$work/lowered" "$work/svg" | sed "s|$work/svg/||" >"$work/lowered.txt"
awk '/^[^ ]/ { file = $0; sub(/:.*/, "", file) } /^  refused/ && file != last { print file; last = file }' "$work/lowered.txt" >"$out/refused.txt"
grep -hoE '^  (refused|altered) [^:]*' "$work/lowered.txt" | sort | uniq -c | sort -rn >"$out/remarks.txt"
diff compare/refused.txt "$out/refused.txt" || { echo "FAILED  other files are refused than compare/refused.txt lists"; status=1; }
"$target/compare/release/pld-svg-compare" "$fonts" compare/known-lowered.tsv "$work/lowered" "$work/svg" "$out/refused.txt" | tee "$out/lowered-pictures.txt" || status=1

rm -rf "$work/svg/suite"
PLD_SVG_SET=$work/svg cargo test --quiet --release --locked --test svg_set -- --nocapture | tee "$out/places.txt" || status=1
exit $status
