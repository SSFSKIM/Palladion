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
    exec nice -n 18 tools/env c++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -fno-fast-math \
      -ffp-contract=off -Icpp/render/tier0/include -Icpp/render/tier0/src "$d/main.cpp" -o "$r/motion" ;;
  check|suite|budget) exec nice -n 18 tools/env "$r/motion" "$1" ;;
  *) exit 2 ;;
esac
