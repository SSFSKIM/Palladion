#!/usr/bin/env bash
# Private, booked runs only. From the checkout root inside tools/env.
# No daemon, presets changed on disk, CI job or production source edits.
set -euo pipefail
arm=${1:?use build, cpu, trace-vulkan, trace-apple, lavapipe, vulkan or metal}
dir=cpp/render/overlay2d/tests/pq_y5
bin=build/release/bin/pld-pq-y5
case "$arm" in
  build)
    cmake --preset release -DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/$dir/attach.cmake"
    set --
    if [[ -n ${PALLADION_BUILD_LOAD:-} ]]; then set -- -- -l "$PALLADION_BUILD_LOAD"; fi
    cmake --build --preset release --target pld-pq-y5 -j "${PQ_BUILD_JOBS:-4}" "$@"
    ;;
  cpu)
    PALLADION_GPU_EXECUTOR=trace-vulkan "$bin" --gtest_filter=PqOverlay.Cpu ;;
  trace-vulkan|trace-apple)
    PALLADION_REQUIRE_GPU=1 PALLADION_GPU_EXECUTOR="$arm" "$bin" --gtest_filter=PqOverlay.Device ;;
  metal|vulkan|lavapipe)
    out=${2:?specify a private artifact directory}
    export PALLADION_BATTERY_EXECUTORS="$arm" GTEST_FILTER=PqOverlay.Device
    unset PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY
    cpp/gpu/testkit/run_battery.sh "$bin" "$out"
    grep -q 'testcase name="Device".*result="completed"' "$out/$arm-run1.xml"
    ;;
  *) echo "unknown executor: $arm" >&2; exit 2 ;;
esac
