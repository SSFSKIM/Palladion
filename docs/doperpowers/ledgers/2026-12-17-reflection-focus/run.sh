#!/usr/bin/env bash
# From checkout root on allocated eng3 only. Never use on a workstation.
set -euo pipefail
test "$PWD" = "$HOME/c1/pq-light-transport"
export PALLADION_RUNTIME_DIR="$PWD/build/reflection-focus"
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
    w=perf/tools/w3d/src/w3d.cpp
    test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
    if [[ ${2:-} = shot ]]; then
        sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
        sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
        exec nice -n 18 c++ -std=c++20 -O3 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic -I"$TMPDIR" "$d/shot.cpp" -o "$TMPDIR/shot"
    fi
    sed -n '22,32p' "$w" > "$TMPDIR/geometry.inc"
    exec nice -n 18 c++ -std=c++20 -O3 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic -I"$TMPDIR" "$d/focus.cpp" -o "$TMPDIR/focus"
fi
if [[ $1 = shot ]]; then exec nice -n 18 "$TMPDIR/shot" "$@"; fi
exec nice -n 18 "$TMPDIR/focus" "$@"
