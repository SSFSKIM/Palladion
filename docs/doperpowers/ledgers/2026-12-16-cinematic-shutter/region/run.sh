#!/usr/bin/env bash
# Untimed private CPU region study. From repo root via tools/on.
set -euo pipefail
d=$(dirname "$0")
export PALLADION_RUNTIME_DIR="$PWD/runtime-580aaa8a"
mkdir -p "$PALLADION_RUNTIME_DIR"
cd "$PALLADION_RUNTIME_DIR"
echo "pid=$$" | tee job.pid
df -h .
test "$(df -Pk . | awk 'END{print $4}')" -ge 52428800
read -r load rest < /proc/loadavg
echo "launch load $load"
test "${load%%.*}" -lt 48 || exit 48
cd ..
if [[ $1 == build ]]; then
    exec nice -n 18 c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic "$d/main.cpp" -o "$PALLADION_RUNTIME_DIR/region"
fi
exec nice -n 18 "$PALLADION_RUNTIME_DIR/region" "$@"
