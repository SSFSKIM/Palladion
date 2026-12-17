#!/usr/bin/env bash
# CPU-only geometry model, not the engine. Run from the repository root.
set -euo pipefail
ulimit -v 1048576
ulimit -c 0
d=$(dirname "$0")
export PALLADION_RUNTIME_DIR="$PWD/build/pq-gpu-driven-rendering"
r="$PALLADION_RUNTIME_DIR"
guard() {
    local load free rest available
    read -r load rest < /proc/loadavg
    available=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
    free=$(df -Pk . | awk 'END{print $4}')
    echo "free_KiB=$free available_KiB=$available load=$load"
    test "$available" -ge 8388608
    test "$free" -gt 52428800
    test "${load%%.*}" -lt 28 || exit 48
}
guard
mkdir -p "$r"
export TMPDIR="$r"
s="$d/../2026-12-17-moving-frontier/projection.h"
test "$(git hash-object "$s")" = ae26b3d4ab8010bbcfc91e6e8fdab9433ebcbb94
sed '/geometry.inc/d; /^struct Face {/,$d' "$s" > "$r/raster.inc"
m=shaders/common/palladion/msaa.slang
test "$(git hash-object "$m")" = f8d1cc9798d6c07c4f4dd0f454c61e6d2c307c20
grep '^static const float2 kSamplePos4' "$m" > "$r/msaa.inc"
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -I"$r" "$d/mixed.cpp" -o "$r/mixed"
guard
exec nice -n 18 "$r/mixed"
