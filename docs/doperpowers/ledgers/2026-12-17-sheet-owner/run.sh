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
j=cpp/daemon/jobs/src/jobs.cpp
test "$(git hash-object "$j")" = f42a5bbfc19df8253b296470a2400887512e51f8
sed -n '364,369p;618,639p' "$j" > "$r/oracle.inc"
nice -n 18 c++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -I"$r" "$d/owner.cpp" -o "$r/owner"
guard
exec nice -n 18 "$r/owner"
