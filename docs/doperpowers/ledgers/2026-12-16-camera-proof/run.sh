#!/usr/bin/env bash
# Untimed. Invoke from the checkout root, one action at a time.
set -euo pipefail
d=$(dirname "$0")
export PALLADION_RUNTIME_DIR="$PWD/build/pq-camera-proof"
free=$(df -Pk . | awk 'END{print $4}')
read -r load rest </proc/loadavg
echo "pid=$$ free_KiB=$free load=$load" >&2
test "$free" -gt 52428800
test "${load%%.*}" -lt 48 || exit 48
mkdir -p "$PALLADION_RUNTIME_DIR"
out="$PALLADION_RUNTIME_DIR/scan"
case $1 in
    build) exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "$d/scan.cpp" -o "$out";;
    check) exec nice -n 18 "$out";;
    *) exit 2;;
esac
