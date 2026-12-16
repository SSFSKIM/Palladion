#!/usr/bin/env bash
# Only on an assigned software executor. Keep the shared battery lock.
set -euo pipefail
test "$(uname)" = Linux
r="$PWD/runtime-580aaa8a"
b="$r/build"
mkdir -p "$r"
echo $$ >"$r/job.pid"
export PALLADION_RUNTIME_DIR="$r" CMAKE_BUILD_PARALLEL_LEVEL=1
read -r load rest </proc/loadavg
echo "pid=$$ launch load=$load"
test "${load%%.*}" -lt 48
test "$(df -Pk .|awk 'END{print $4}')" -ge 52428800
case "$1" in
  configure) TMPDIR="$r" exec nice -n 18 tools/env cmake --preset release -B "$b" \
    -DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/$(dirname "$0")/include.cmake" ;;
  build) TMPDIR="$r" exec nice -n 18 tools/env cmake --build "$b" -j1 --target pld-placement pld-foil-area ;;
  area) TMPDIR="$r" exec nice -n 18 tools/env "$b/bin/pld-foil-area" ;;
  Flat|Source|Stress|Retry|Foil|Direct|Gloss|Holdout|Replay|Shift|Blind)
    for name in $(compgen -e); do
      case "$name" in
        VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
        GTEST_*|VK_*|PALLADION_GPU_*|PALLADION_VIEW_TIMING) unset "$name" ;;
      esac
    done
    export GTEST_FILTER="Placement.$1" PALLADION_BATTERY_EXECUTORS=lavapipe LP_NUM_THREADS=1
    nice -n 18 tools/env cpp/gpu/testkit/run_battery.sh "$b/bin/pld-placement" "$r/$1" \
      --gtest_repeat=1 --gtest_fail_if_no_test_selected |
      awk -v t="$GTEST_FILTER" '/^== /{runs++;driver=$2}
        /^\[ +OK +\]/ && $4==t && driver=="lavapipe"{ok++} {print}
        END{if (runs!=1 || ok!=1) exit 1}' ;;
  *) exit 2 ;;
esac
