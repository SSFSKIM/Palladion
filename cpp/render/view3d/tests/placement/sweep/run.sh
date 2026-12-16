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
test "${load%%.*}" -lt 18 && test "$disk" -ge 52428800 && test "$mem" -ge 25165824 || exit 48
if ps -eo comm= | grep -E '^(ld|ld[.].*|lld|collect2)$'; then exit 49; fi
ulimit -v 1048576
case "$1" in
  build) exec nice -n 18 tools/env bash -c '
    exec c++ -std=c++20 -Wall -Wextra -Wpedantic -O3 -fno-fast-math -ffp-contract=off \
      "$1"/main.cpp $(pkg-config --cflags --libs OpenColorIO) \
      -Wl,-rpath,"$(pkg-config --variable=libdir OpenColorIO)" -o "$2"/sweep' _ "$d" "$r" ;;
  check|compare|wall|fallback|time|collapse) exec nice -n 18 tools/env "$r/sweep" "$1" ;;
  *) exit 2 ;;
esac
