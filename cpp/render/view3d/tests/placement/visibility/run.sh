#!/usr/bin/env bash
# Standalone CPU only. The importer uses the pinned W3d mesh constructors
# and explicit motion, not the engine or a graphics driver.
set -euo pipefail
test "$(uname)" = Linux
d=$(dirname "$0")
r="$PWD/runtime-580aaa8a"
mkdir -p "$r"
echo $$ >"$r/job.pid"
export TMPDIR="$r" PALLADION_RUNTIME_DIR="$r"
read -r load rest </proc/loadavg
echo "pid=$$ launch load=$load"
test "${load%%.*}" -lt 48
test "$(df -Pk . | awk 'END{print $4}')" -ge 52428800
case "$1" in
  build)
    w=perf/tools/w3d/src/w3d.cpp
    test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
    sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$r/geometry.inc"
    sed -n '239,294p' "$w" > "$r/draws.inc"
    exec nice -n 18 tools/env c++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -fno-fast-math \
      -ffp-contract=off -I"$r" "$d/main.cpp" -o "$r/visibility" ;;
  check|growth|frame) exec nice -n 18 tools/env "$r/visibility" "$1" ;;
  *) exit 2 ;;
esac
