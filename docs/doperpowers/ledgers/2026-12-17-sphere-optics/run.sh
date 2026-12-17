#!/usr/bin/env bash
# From checkout root on allocated eng3 only. Never use on a workstation.
set -euo pipefail
test "$PWD" = "$HOME/c1/pq-light-transport"
export PALLADION_RUNTIME_DIR="$PWD/build/sphere-optics"
export TMPDIR="$PALLADION_RUNTIME_DIR"
d=$(dirname "$0")
read -r load rest </proc/loadavg
mem=$(awk '/^MemAvailable:/{print $2}' /proc/meminfo)
disk=$(df -Pk . | awk 'END{print $4}')
echo "launch load=$load availableKiB=$mem diskKiB=$disk" >&2
test "${load%%.*}" -lt 28 && test "$mem" -gt 20971520 && test "$disk" -gt 52428800 || exit 48
if ps -e -o comm= | grep -E '^(ld|ld[.](lld|gold|bfd)|collect2|mold|lld)$' >&2; then exit 49; fi
mkdir -p "$TMPDIR"
ulimit -v 1048576
ulimit -c 0
if [[ $1 = build ]]; then
    exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "$d/sphere.cpp" -o "$TMPDIR/sphere"
fi
exec nice -n 18 "$TMPDIR/sphere" "$@"
