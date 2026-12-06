#!/bin/sh
# Builds w3d_gen and slug_selftest out of tree. -ffp-contract=off keeps the CPU Slug oracle's float
# arithmetic unfused, as the shader port's reference.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
out="${OUT:-$HOME/.local/share/palladion-s3/build-gen}"
mkdir -p "$out"
flags="-std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra"
clang++ $flags -c "$here/slug_build.cpp" -o "$out/slug_build.o"
clang++ $flags "$here/w3d_gen.cpp" "$out/slug_build.o" -o "$out/w3d_gen"
clang++ $flags "$here/slug_selftest.cpp" "$out/slug_build.o" -o "$out/slug_selftest"
echo "built $out/w3d_gen $out/slug_selftest"
