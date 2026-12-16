#!/usr/bin/env bash
# Linux, standalone CPU-only study. One nicely scheduled process.
set -euo pipefail
d=$(dirname "$0")
r=$PWD/runtime-580aaa8a
export PALLADION_RUNTIME_DIR="$r"
bash "$d/../run.sh" inputs
echo $$ > "$r/job.pid"
if [[ $1 == build ]]; then
    exec nice -n 18 c++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off -I"$r" "$d/main.cpp" -o "$r/gloss"
fi
exec nice -n 18 "$r/gloss" "$@"
