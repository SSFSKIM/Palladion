#!/usr/bin/env bash
# Standalone Linux CPU experiment only. From the repository root.
set -euo pipefail
d=$(dirname "$0")
r=$PWD/runtime-580aaa8a
export PALLADION_RUNTIME_DIR=$r
mkdir -p "$r"
echo "$$" > "$r/job.pid"
df -h .
test "$(df -Pk . | awk 'END{print $4}')" -ge 52428800
read -r load rest < /proc/loadavg
echo "pid=$$ launch load $load"
test "${load%%.*}" -lt 48 || exit 48
if [[ $1 == build || $1 == inputs || $1 == order ]]; then
    # Reuse the actual mesh constructors, draw list and explicit motion function
    # without building the FlatBuffers/typesetting or GPU-linked test binary.
    w=perf/tools/w3d/src/w3d.cpp
    test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
    sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$r/geometry.inc"
    sed -n '239,294p' "$w" > "$r/draws.inc"
    if [[ $1 == inputs ]]; then exit 0; fi
    if [[ $1 == order ]]; then
        exec nice -n 18 c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off -I"$r" "$d/order.cpp" -o "$r/order"
    fi
    exec nice -n 18 c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off -I"$r" "$d/probe.cpp" -o "$r/probe"
fi
if [[ $1 == replay ]]; then exec nice -n 18 "$r/order"; fi
exec nice -n 18 "$r/probe" "$@"
