#!/usr/bin/env bash
# From checkout root on allocated eng3 only. Never use on a workstation.
set -euo pipefail
test "$PWD" = "$HOME/c1/pq-light-transport"
export PALLADION_RUNTIME_DIR="$PWD/build/relight-bounds"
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
    sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
    sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
    h=cpp/render/tier1/src/tier1.cpp
    test "$(git hash-object "$h")" = 23373540ae5e0ddc20b3b8bddd1dd5f59ee1782d
    sed -n '184,207p' "$h" > "$TMPDIR/half.inc"
    flags=()
    if [[ ${2:-} = ramp ]]; then flags+=(-DRAMP); fi
    if [[ ${2:-} = many ]]; then flags+=(-DMANY); fi
    if [[ ${2:-} = block ]]; then flags+=(-DMANY -DBLOCK); fi
    if [[ ${2:-} = pair ]]; then flags+=(-DMANY -DPAIR); fi
    if [[ ${2:-} = fit ]]; then flags+=(-DMANY -DFIT); fi
    if [[ ${2:-} = palette ]]; then flags+=(-DMANY -DFIT -DPALETTE); fi
    if [[ ${2:-} = active ]]; then flags+=(-DMANY -DFIT -DPALETTE -DACTIVE); fi
    if [[ ${2:-} = exposure ]]; then flags+=(-DMANY -DFIT -DPALETTE -DEXPOSURE); fi
    if [[ ${2:-} = glint ]]; then flags+=(-DMANY -DGLINT); fi
    if [[ ${2:-} = review ]]; then
        flags+=(-DMANY -DGLINT -DREVIEW)
        j=cpp/daemon/jobs/src/jobs.cpp
        test "$(git hash-object "$j")" = f42a5bbfc19df8253b296470a2400887512e51f8
        sed -n '364,369p;623,639p' "$j" > "$TMPDIR/sheet.inc"
    fi
    if [[ ${2:-} = origin ]]; then
        flags+=(-DMANY -DORIGIN)
        test "$(git hash-object cpp/eval/src/frame_snapshot.cpp)" = 13563875271a19ec5909da3b99b7ef70dbfcb477
        sed -n '74,99p' "$h" > "$TMPDIR/inverse.inc"
    fi
    exec nice -n 18 c++ -std=c++20 -O3 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "${flags[@]}" -I"$TMPDIR" "$d/bounds.cpp" -o "$TMPDIR/bounds"
fi
exec nice -n 18 "$TMPDIR/bounds" "$@"
