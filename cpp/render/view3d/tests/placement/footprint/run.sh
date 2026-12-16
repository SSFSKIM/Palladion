#!/usr/bin/env bash
# Standalone CPU integration; no graphics backend, no project build.
set -euo pipefail
test "$(uname)" = Linux
d="$(dirname "$0")"
r="$PWD/runtime-580aaa8a"
mkdir -p "$r"
echo $$ > "$r/job.pid"
export TMPDIR="$r" PALLADION_RUNTIME_DIR="$r"
read -r load rest </proc/loadavg
echo "pid=$$ launch load=$load"
test "${load%%.*}" -lt 48
test "$(df -Pk . | awk 'END{print $4}')" -ge 52428800
case "$1" in
  build) exec nice -n 18 tools/env bash -c '
    c++ -std=c++20 -Wall -Wextra -Wpedantic -O3 -fno-fast-math -ffp-contract=off \
      "$1"/main.cpp $(pkg-config --cflags --libs OpenColorIO) \
      -Wl,-rpath,"$(pkg-config --variable=libdir OpenColorIO)" -o "$2"/footprint' _ "$d" "$r" ;;
  check|compare) exec nice -n 18 tools/env "$r/footprint" "$1" ;;
  *) exit 2 ;;
esac
