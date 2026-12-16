#!/usr/bin/env bash
set -euo pipefail
# Only the explicit timing job may run without validation. No inherited cost,
# churn, sharded or software-executor selection.
unset PALLADION_GPU_HANG_TESTS PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE \
  PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_COST \
  PALLADION_GPU_MUTATIONS PALLADION_GPU_EXECUTOR PALLADION_VIEW_TIMING \
  MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE
for name in $(compgen -e); do
  case "$name" in
    VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$name" ;;
  esac
done
case "${PALLADION_GATE_HOST-}" in
  l4) export PALLADION_BATTERY_EXECUTORS=vulkan ;;
  mac) export PALLADION_BATTERY_EXECUTORS=metal ;;
  *) echo "n4-view3d: expected l4 or mac" >&2; exit 2 ;;
esac
suite=ViewControl
case "${3-pixels}" in
  pixels) cases=(LegacyOverlayAfterOverlayFree FourMoversWithFixedCameraAndCards DeepColourAndOpeningPick) ;;
  mixed) cases=(MixedFrames) ;;
  forecast) cases=(ForecastViews) ;;
  capacity) cases=(CapacityViews) ;;
  policy) cases=(PolicyViews) ;;
  requested) cases=(RequestedViews) ;;
  colour) cases=(LargeColour) ;;
  factors) cases=(FixedLight) ;;
  history) cases=(PackedHistory) ;;
  picture) cases=(PictureReuse) ;;
  relight) cases=(RelightEdits) ;;
  slope|slope-time) cases=(RequestSlope) ;;
  cycle) cases=(RecycledViews) ;;
  learn) cases=(LearnedViews) ;;
  pressure|timing) cases=(PressureManyDraws PressureOneMesh) ;;
  interval) cases=(RecycledViews) ;;
  *) echo "n4-view3d: unknown job" >&2; exit 2 ;;
esac

if [[ ${3-} == timing || ${3-} == interval || ${3-} == slope-time ]]; then
  : "${PALLADION_MEASURE_LOCK_FILE:?timing job must run under tools/measure}"
  suite=ViewTiming
  export PALLADION_GPU_EXECUTOR="$PALLADION_BATTERY_EXECUTORS" PALLADION_REQUIRE_GPU=1
  export VK_LOADER_LAYERS_DISABLE='~implicit~' PALLADION_GPU_NO_VALIDATION=1 PALLADION_VIEW_TIMING=1
  if [[ $(uname -s) == Linux ]]; then
    echo "uptime token: $(</proc/sys/kernel/random/boot_id)"
  fi
fi

# The battery forces Metal validation. For the independent timing job
# keep its live-pid exclusion and publish the actual test pid before exec.
run_case() {
  local bin=$1 out=$2
  local args=(--gtest_repeat=1 --gtest_fail_if_no_test_selected)
  if [[ $suite == ViewControl ]]; then
    cpp/gpu/testkit/run_battery.sh "$bin" "$out" "${args[@]}"
    return
  fi
  local lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid" old pid rc=0
  old=$(cat "$lock" 2>/dev/null || true)
  if [[ -n $old ]] && kill -0 "$old" 2>/dev/null; then
    echo "n4-view3d: battery pid $old is still running" >&2
    return 3
  fi
  mkdir -p "$out"
  export PALLADION_GPU_ARTIFACTS="$out"
  echo "== $PALLADION_GPU_EXECUTOR no-validation"
  uptime
  sh -c 'echo "$$" > "$1" || exit 3; shift; exec "$@"' sh "$lock" "$bin" "${args[@]}" --gtest_output="xml:$out/test.xml" &
  pid=$!
  trap 'kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; exit 143' TERM INT
  wait "$pid" || rc=$?
  trap - TERM INT
  if [[ $(cat "$lock" 2>/dev/null || true) == "$pid" ]]; then rm -f "$lock"; fi
  return "$rc"
}
for test in "${cases[@]}"; do
  export GTEST_FILTER="$suite.$test"
  run_case "$1" "$2/$GTEST_FILTER" |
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
