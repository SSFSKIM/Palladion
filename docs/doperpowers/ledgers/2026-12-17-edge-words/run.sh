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
w=perf/tools/w3d/src/w3d.cpp
test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$r/geometry.inc"
sed -n '239,294p' "$w" > "$r/draws.inc"
p="$d/../2026-12-17-moving-frontier/projection.h"
test "$(git hash-object "$p")" = ae26b3d4ab8010bbcfc91e6e8fdab9433ebcbb94
sed 's/Scene(int w,int frame/Scene(int w,double frame/' "$p" > "$r/orbit.h"
test "$(git hash-object "$d/../2026-12-17-shallow/shallow.cpp")" = a161407f63739916fd75f7aa6a7afe163db99c22
h=cpp/render/tier1/src/tier1.cpp
test "$(git hash-object "$h")" = 23373540ae5e0ddc20b3b8bddd1dd5f59ee1782d
sed -n '184,207p' "$h" > "$r/half.inc"
front="$d/../2026-12-17-pick-front"
test "$(git hash-object "$front/pick.cpp")" = cda1baaddb831ab138e6b157d14c205318b7a316
# Reuse the full fold, verdict model and fixture constructors; supply our own sink.
sed '/^Pose\* bill=/,/^\/\/ Synthetic fixtures/d; /^void controls()/,$d' "$front/pick.cpp" > "$r/fold.h"
echo '}' >> "$r/fold.h"
core=cpp/gpu/src/core.h
test "$(git hash-object "$core")" = f6f0d34729e1de4018919547ac06e1e2baedbabd
sed -n '24,54p' "$core" > "$r/charge.h"
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -I"$r" -I"$front" "$d/edge.cpp" -o "$r/edge"
guard
exec nice -n 18 "$r/edge"
