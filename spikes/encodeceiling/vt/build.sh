#!/bin/bash
# Builds vtceil with clang directly (no CMake), the same way on any Apple Silicon Mac.
# Usage: spikes/encodeceiling/vt/build.sh [build_dir]   (default: spikes/encodeceiling/vt/build) -> <build_dir>/vtceil
# The binary carries the load guard of GPU test binaries (cmake/gpu_test_guard.cpp: PALLADION_LOAD_CEILING / _STOP
# from tools/env's machine.env) and a hash of its sources, which every JSON line records as "build".
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
OUT="${1:-$HERE/build}"
mkdir -p "$OUT"
HASH=$(cat "$HERE/vtceil.mm" "$HERE/convert.h" "$ROOT/cmake/gpu_test_guard.cpp" | shasum -a 256 | cut -c1-12)
FLAGS=(-std=c++20 -O2 -g -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
clang++ "${FLAGS[@]}" -x objective-c++ -fobjc-arc -DVTCEIL_BUILD="\"$HASH\"" -c "$HERE/vtceil.mm" -o "$OUT/vtceil.o" &
clang++ "${FLAGS[@]}" -c "$ROOT/cmake/gpu_test_guard.cpp" -o "$OUT/gpu_test_guard.o" &
wait %1 && wait %2
clang++ "$OUT/vtceil.o" "$OUT/gpu_test_guard.o" -o "$OUT/vtceil" -framework Foundation -framework AVFoundation -framework VideoToolbox \
  -framework CoreMedia -framework CoreVideo -framework IOSurface
echo "built $OUT/vtceil ($HASH)"
