#!/usr/bin/env bash
# Linux only. No configure of the default build tree, no native execution.
set -euo pipefail
d=cpp/render/view3d/tests/shutter
r="$PWD/runtime-580aaa8a"
b="$r/build"
export PALLADION_RUNTIME_DIR="$r"
bash "$d/run.sh" inputs
export TMPDIR="$r"
export CMAKE_BUILD_PARALLEL_LEVEL=1
echo $$ > "$r/job.pid"
case ${1-} in
    configure)
        exec nice -n 18 tools/env cmake --preset release -B "$b" \
            -DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/$d/include.cmake" ;;
    build)
        exec nice -n 18 tools/env cmake --build "$b" -j1 --target pld-shutter-trial ;;
    trace)
        exec nice -n 18 tools/env "$b/bin/pld-shutter-trial" \
            --gtest_filter=Shutter.Trace --gtest_repeat=1 --gtest_fail_if_no_test_selected ;;
    *) echo 'expected configure, build or trace' >&2; exit 2 ;;
esac
