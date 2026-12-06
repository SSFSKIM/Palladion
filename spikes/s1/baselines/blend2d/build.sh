#!/usr/bin/env bash
# Build pdl_blend2d. Usage: build.sh [BLEND2D_SRC_PARENT]  (dir holding blend2d/ and asmjit/)
# Fetches the pinned Blend2D + AsmJit if absent, builds Blend2D static (Release), then the harness.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="${1:-$HOME/.local/share/palladion-spikes/s1-baselines/src}"
BLEND2D_COMMIT=58ca9460b4138af6e793184682e9324e0a8053b2   # v0.21.3, 2026-09-05
ASMJIT_COMMIT=6a6cca88d6dccef4c5c1d258b9e12d8699dff842    # 2026-09-05, ABI v1_22
mkdir -p "$src"
[ -d "$src/blend2d" ] || git clone -q https://github.com/blend2d/blend2d "$src/blend2d"
[ -d "$src/asmjit" ] || git clone -q https://github.com/asmjit/asmjit "$src/asmjit"
git -C "$src/blend2d" checkout -q "$BLEND2D_COMMIT"
git -C "$src/asmjit" checkout -q "$ASMJIT_COMMIT"
CXX="${CXX:-c++}"
if [ ! -f "$src/blend2d/build-rel/libblend2d.a" ]; then
  cmake -S "$src/blend2d" -B "$src/blend2d/build-rel" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$CXX" -DBLEND2D_STATIC=ON -DASMJIT_DIR="$src/asmjit" >/dev/null
  ninja -C "$src/blend2d/build-rel" >/dev/null
fi
out="${OUT:-$here/build}"
mkdir -p "$out"
extra=""
[ "$(uname)" = "Linux" ] && extra="-lpthread -lrt -ldl"
# s1util (our filters/downsample) is built for the host CPU, like the libraries' own runtime
# SIMD dispatch (Blend2D JIT, vello fearless_simd); pdl_vello gets the same via CXXFLAGS.
arch="${S1_ARCH:--march=native}"
[ "$(uname -m)" = "arm64" ] && arch="${S1_ARCH:--mcpu=native}"
"$CXX" -std=c++20 -O3 $arch -DNDEBUG -DBL_STATIC -I"$src/blend2d" \
  "$here/pdl_blend2d.cpp" "$here/../common/s1util.cpp" \
  "$src/blend2d/build-rel/libblend2d.a" -lz $extra -o "$out/pdl_blend2d"
echo "built $out/pdl_blend2d"
