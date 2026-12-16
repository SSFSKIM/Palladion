#!/usr/bin/env bash
set -euo pipefail
d=$(dirname "$0")
export PALLADION_RUNTIME_DIR="$PWD/build/pq-gpu-driven-rendering"
guard() {
    local load free rest
    read -r load rest < /proc/loadavg
    free=$(df -Pk . | awk 'END{print $4}')
    echo "free_KiB=$free load=$load"
    test "$free" -gt 52428800
    test "${load%%.*}" -lt "$1" || exit 48
}
guard 12
mkdir -p "$PALLADION_RUNTIME_DIR"
export TMPDIR="$PALLADION_RUNTIME_DIR"
out="$PALLADION_RUNTIME_DIR/probe"
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra "$d/probe.cpp" -o "$out"
guard 48
exec nice -n 18 "$out"
