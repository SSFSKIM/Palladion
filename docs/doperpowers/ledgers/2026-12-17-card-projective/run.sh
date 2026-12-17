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
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra "$d/projective.cpp" -o "$TMPDIR/projective"
guard
exec nice -n 18 "$TMPDIR/projective"
