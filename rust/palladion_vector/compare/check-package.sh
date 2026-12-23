#!/bin/bash
# The import as scene packages, on real files: compare/check-package.sh ILLUSTRATIONS.tar.gz RESVG.tar.gz DRAW OUT
#
# Writes a package of each of S2's 880 illustrations and of the files of resvg 0.51.0's own suite (blobs of
# ci/blobs/c2.json), draws its first frame with DRAW (pld-n5-package) on the CPU, and compares that with the picture the
# unpatched resvg makes. refused.txt lists the files the renderer's terms can't say, known-package.tsv those that
# differ. OUT gets the results; nothing of the files themselves.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
illustrations=$(realpath "$1") resvg=$(realpath "$2") draw=$(realpath "$3")
mkdir -p "$4"
out=$(realpath "$4")
work=$(mktemp -d "${TMPDIR:-/tmp}/pld-svg.XXXXXX")
trap 'rm -rf "$work"' EXIT
fonts=$work/fonts
target=${CARGO_TARGET_DIR:-$here/target}
PATH=$PATH:$HOME/.cargo/bin

mkdir -p "$fonts" "$work/svg"
cp "$here"/fonts/*.ttf "$here"/../palladion_typeset/fonts/*.[ot]tf "$fonts"
tar -xzf "$illustrations" -C "$work/svg"
tar -xzf "$resvg" -C "$work" resvg-0.51.0/crates/resvg/tests/tests
mv "$work/resvg-0.51.0/crates/resvg/tests/tests" "$work/svg/suite"

cd "$here"
export CARGO_TARGET_DIR=$target
cargo build --quiet --release --locked
CARGO_TARGET_DIR=$target/compare cargo build --quiet --release --locked --manifest-path compare/Cargo.toml

"$target/release/pld-vector" package --fit --fonts "$fonts" "$work/drawn" "$work/svg" >/dev/null
# A picture it can't draw is missing below.
find "$work/drawn" -name '*.wire' -print0 | xargs -0 -P 8 -n 16 "$draw" 600 2>&1 | sed "s|$work/drawn/||" >"$out/not-drawn.txt" || true
"$target/compare/release/pld-svg-pictures" "$fonts" compare/known-package.tsv compare/refused.txt "$work/drawn" "$work/svg" ${PLD_SVG_PICTURES:+"$PLD_SVG_PICTURES"} | tee "$out/package-pictures.txt"
