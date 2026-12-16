#!/usr/bin/env bash
set -euo pipefail
ulimit -v 1048576
ulimit -c 0
d=$(dirname "$0")
export PALLADION_RUNTIME_DIR="$PWD/build/pq-gpu-driven-rendering"
guard() {
    local load free available rest
    read -r load rest < /proc/loadavg
    available=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
    free=$(df -Pk . | awk 'END{print $4}')
    echo "free_KiB=$free available_KiB=$available load=$load"
    test "$available" -gt 2097152
    test "$free" -gt 52428800
    test "${load%%.*}" -lt 18 || exit 48
}
guard
mkdir -p "$PALLADION_RUNTIME_DIR"
export TMPDIR="$PALLADION_RUNTIME_DIR"
test "$(git hash-object examples/expr_surface/scene.py)" = 664e36f5e4bf7896c143c967144cd4c14a65e6ce
test "$(git hash-object examples/vertex_form/scene.py)" = 4473edd4046571119ee2e1f49c8469ff571dd2a4
test "$(git hash-object examples/foundation_seams/scene.py)" = 1d41cc599c97c99a0b867ca074c1004898b6627e
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra "$d/rows.cpp" -o "$TMPDIR/rows"
guard
exec nice -n 18 "$TMPDIR/rows"
