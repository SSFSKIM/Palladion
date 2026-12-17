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
test "$(git hash-object perf/c11/library/cube_shell/scene.py)" = fa31f0b9c4f713fdc00936f92fa22e512def2fb9
s="$d/../2026-12-17-view-runs/scene.h"
test "$(git hash-object "$s")" = 62ff3378f1b7c2040f7367e33c4fb01498e99c03
sed '/^struct Film {/,$d' "$s" > "$r/view.inc"
h=cpp/render/tier1/src/tier1.cpp
test "$(git hash-object "$h")" = 23373540ae5e0ddc20b3b8bddd1dd5f59ee1782d
sed -n '184,207p' "$h" > "$r/half.inc"
m=shaders/common/palladion/msaa.slang
test "$(git hash-object "$m")" = f8d1cc9798d6c07c4f4dd0f454c61e6d2c307c20
grep '^static const float2 kSamplePos4' "$m" > "$r/msaa.inc"
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -I"$r" "$d/slices.cpp" -o "$r/slices"
guard
exec nice -n 18 "$r/slices"
