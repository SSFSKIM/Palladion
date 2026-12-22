#!/usr/bin/env bash
set -euo pipefail
# Hardware validation first. Only the timed jobs then measure; never
# inherit cost, churn, sharding or a software executor.
unset PALLADION_GPU_HANG_TESTS PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE \
  PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_COST \
  PALLADION_GPU_MUTATIONS PALLADION_GPU_EXECUTOR PALLADION_VIEW_TIMING \
  MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE
for name in $(compgen -e); do
  case "$name" in
    VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
    GTEST_*|VK_*|MTL_*) unset "$name" ;;
  esac
done
case "${PALLADION_GATE_HOST-}" in
  l4) export PALLADION_BATTERY_EXECUTORS=vulkan ;;
  mac) export PALLADION_BATTERY_EXECUTORS=metal ;;
  *) echo "n4-view3d: expected l4 or mac" >&2; exit 2 ;;
esac
suite=ViewControl
case "${3-pixels}" in
  pixels) cases=(LegacyOverlayAfterOverlayFree FourMoversWithFixedCameraAndCards DeepColourAndOpeningPick Opacity) ;;
  forecast) cases=(ForecastViews) ;;
  capacity) cases=(CapacityViews) ;;
  policy) cases=(PolicyViews) ;;
  requested) cases=(RequestedViews) ;;
  colour) cases=(LargeColour) ;;
  cards|card-cost) cases=(CardCost) ;;
  regions) cases=(ViewRegions LargeColour RegionPairs) ;;
  breakdown) cases=(Breakdown) ;;
  foldgroup) suite=FoldGroup cases=(Validated) ;;
  # The gate requires the validated job first and holds the measurement
  # lock. Do not use the battery here: it would enable Metal validation.
  regions-time|breakdown-time|foldgroup-time)
    timing=ViewTiming.LargeColour
    if [[ $3 == breakdown-time ]]; then timing=ViewTiming.Breakdown; fi
    if [[ $3 == foldgroup-time ]]; then timing=FoldGroupTiming.Passes; fi
    export PALLADION_GPU_EXECUTOR="$PALLADION_BATTERY_EXECUTORS" PALLADION_REQUIRE_GPU=1
    export PALLADION_GPU_NO_VALIDATION=1 PALLADION_VIEW_TIMING=1
    "$1" --gtest_filter="$timing" --gtest_repeat=1 --gtest_fail_if_no_test_selected |
      awk -v test="$timing" '/^\[ +OK +\]/ && $4 == test { ok++ } { print } END { if (ok != 1) exit 1 }'
    exit 0 ;;
  tail) cases=(ParallelTail ParallelTailLarge) ;;
  cycle) cases=(RecycledViews) ;;
  learn) cases=(LearnedViews) ;;
  *) echo "n4-view3d: unknown job" >&2; exit 2 ;;
esac

for test in "${cases[@]}"; do
  export GTEST_FILTER="$suite.$test"
  cpp/gpu/testkit/run_battery.sh "$1" "$2/$GTEST_FILTER" --gtest_repeat=1 --gtest_fail_if_no_test_selected |
    awk -v test="$GTEST_FILTER" -v host="$PALLADION_BATTERY_EXECUTORS" '
      /^== / { runs++; executor=$2 }
      /^\[ +OK +\]/ && $4 == test && executor == host { ok++ }
      { print }
      END {
        if (runs != 1 || ok != 1) {
          print "n4-view3d: missing unique pass for " test " on " host
          exit 1
        }
      }'
done

case "${3-pixels}" in
  tail) cost=ParallelTail ;;
  card-cost) cost=CardCost ;;
  *) cost= ;;
esac
if [[ -n $cost ]]; then
  # check.sh and the battery run in separate processes: no validation
  # environment from the first device can leak into the cost device.
  unset GTEST_FILTER
  mkdir -p "$2/cost"
  # The NVIDIA utilization sample can still include the validation run.
  # Let that interval expire before (not instead of) the quiet check.
  if [[ $PALLADION_GATE_HOST == l4 ]]; then sleep 2; fi
  tools/measure --quiet-gpu env PALLADION_GPU_EXECUTOR="$PALLADION_BATTERY_EXECUTORS" \
    PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 PALLADION_VIEW_TIMING=1 \
    PALLADION_GPU_ARTIFACTS="$2/cost" "$1" --gtest_filter="ViewCost.$cost" \
    --gtest_repeat=1 --gtest_fail_if_no_test_selected 2>&1 | tee "$2/cost.log"
  grep -q "^\[       OK \] ViewCost\.$cost " "$2/cost.log"
fi
