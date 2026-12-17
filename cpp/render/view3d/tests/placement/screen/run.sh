#!/usr/bin/env bash
# Only on the assigned CPU lane after coordinator confirmation.
set -euo pipefail
test "$(uname)" = Linux
d="$(dirname "$0")"
r="$PWD/runtime-580aaa8a"
mkdir -p "$r"
echo $$ > "$r/job.pid"
export TMPDIR="$r" PALLADION_RUNTIME_DIR="$r"
read -r load rest </proc/loadavg
mem=$(awk '/^MemAvailable:/{print $2}' /proc/meminfo)
disk=$(df -Pk . | awk 'END{print $4}')
echo "pid=$$ load=$load availableKiB=$mem diskKiB=$disk"
test "${load%%.*}" -lt 28 && test "$disk" -ge 52428800 && test "$mem" -ge 25165824 || exit 48
if ps -eo comm= | grep -E '^(ld|ld[.].*|lld|collect2)$'; then exit 49; fi
ulimit -v 1048576
case "$1" in
  build)
    w=perf/tools/w3d/src/w3d.cpp
    test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
    sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$r/geometry.inc"
    sed -n '239,294p' "$w" > "$r/draws.inc"
    exec nice -n 18 tools/env c++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -fno-fast-math \
      -ffp-contract=off -I"$r" -Icpp/render/tier0/include -Icpp/render/tier0/src "$d/main.cpp" -o "$r/screen" ;;
  check|patterns|motion|cache|conditional|mesh) exec nice -n 18 tools/env "$r/screen" "$1" ;;
  *) exit 2 ;;
esac
