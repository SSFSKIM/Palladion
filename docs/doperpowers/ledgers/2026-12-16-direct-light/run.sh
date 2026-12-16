#!/usr/bin/env bash
# From the checkout root. Untimed, single-threaded CPU pilot only.
set -euo pipefail
d=$(dirname "$0")
export PALLADION_RUNTIME_DIR="$PWD/runtime-580aaa8a"
df -h . >&2
test "$(df -Pk . | awk 'END{print $4}')" -gt 52428800
read -r load rest </proc/loadavg
echo "launch load $load" >&2
test "${load%%.*}" -lt 48 || exit 48
mkdir -p "$PALLADION_RUNTIME_DIR"
echo $$ > "$PALLADION_RUNTIME_DIR/job.pid"
b="$PALLADION_RUNTIME_DIR/pilot"
if [[ $1 == build ]]; then
    exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "$d/pilot.cpp" -o "$b"
fi
exec nice -n 18 "$b" "$@"
