#!/usr/bin/env bash
# From checkout root on allocated eng3 only. Never use on a workstation.
set -euo pipefail
test "$PWD" = "$HOME/c1/pq-light-transport"
export PALLADION_RUNTIME_DIR="$PWD/build/flux"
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
b="$TMPDIR/probe"
if [[ $1 = bounce-build ]]; then
    exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "$d/relay_diffuse.cpp" -o "$TMPDIR/diffuse"
fi
if [[ $1 = bounce || $1 = stale ]]; then
    exec nice -n 18 "$TMPDIR/diffuse" "$@"
fi
if [[ $1 = sheets-build || $1 = receiver-build ]]; then
    # Same pinned W-3d source sections as the 5f6681ad6 indexed study.
    w=perf/tools/w3d/src/w3d.cpp
    test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
    sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
    sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
    mode=()
    if [[ $1 = receiver-build ]]; then mode+=(-DRECEIVER_STUDY); fi
    exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "${mode[@]}" -I"$TMPDIR" "$d/sheets.cpp" -o "$TMPDIR/sheets"
fi
case "$1" in
    sheets|parity|quality|nocorner|unstitched|moments|product|weighted|raster|receivers|wrongside|chart|nodepth)
        exec nice -n 18 "$TMPDIR/sheets" "$@" ;;
esac
if [[ $1 = build ]]; then
    exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "$d/probe.cpp" -o "$b"
fi
exec nice -n 18 "$b" "$@"
