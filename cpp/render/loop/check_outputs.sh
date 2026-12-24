#!/usr/bin/env bash
# The output kinds' GPU tests (S16) on this host, through the battery script: `n4-loop-outputs` in
# ci/jobs.d/n4-loop.toml. Run from the checkout root, inside tools/env.
#   cpp/render/loop/check_outputs.sh <directory of the test binaries> <out>
# pld_loop_output_gpu_test and pld_view3d_raster_gpu_test (the kinds composed from a view's raster, against the passes
# they replace; its directory is beside the loop's) run on every executor of the host; pld_loop_output_baseline_test on the host's own API
# alone, since it opens that device whatever executor is named. Each run must have run its cases under validation and
# say so in its log: the baseline skips, and passes, where no device opens.
#   cpp/render/loop/check_outputs.sh --log <gpu|baseline> < log
# checks one run's log alone.
set -euo pipefail

# A run's log, printed through. Every executor that started must have reported an active validation (Metal's shader
# validation too); a baseline run must hold the comparison itself, one line an extent.
check_log() {
  awk -v what="$1" '
    { print }
    /^== / { ex = $2; if (!(ex in ran)) order[++n] = ex; ran[ex] = 1 }
    /^\[outputs\] device validation ON \(api/ { if (ex != "metal" || /^\[outputs\] device validation ON \(api, shader:/) on[ex] = 1 }
    /^\[outputs\] present Converter against the kinds on (metal|vulkan) \(validation on\), / { compared[ex]++ }
    /^\[  SKIPPED \]/ { skipped[ex] = 1 }
    END {
      if (!n) { print "n4-loop-outputs: no executor ran"; exit 1 }
      for (i = 1; i <= n; i++) {
        ex = order[i]
        if (skipped[ex]) { print "n4-loop-outputs: a case was skipped on " ex; bad = 1 }
        if (what == "gpu" && !on[ex]) { print "n4-loop-outputs: no active validation reported on " ex; bad = 1 }
        if (what == "baseline" && compared[ex] < 3) {
          print "n4-loop-outputs: the baseline did not compare the present Converter at its three extents, under validation, on " ex
          bad = 1
        }
      }
      exit bad
    }'
}

if [ "${1-}" = --log ]; then
  case "${2-}" in gpu|baseline) check_log "$2"; exit ;; *) echo "check_outputs.sh: --log gpu or baseline" >&2; exit 2 ;; esac
fi

bins="${1:?usage: check_outputs.sh <directory of the test binaries> <out>}"
out="${2:?usage: check_outputs.sh <directory of the test binaries> <out>}"
case "${PALLADION_GATE_HOST-}" in
  mac) native=metal ;;
  l4) native=vulkan ;;
  *) echo "n4-loop-outputs: expected the mac or l4 host" >&2; exit 2 ;;
esac
# The battery's own modes and a validation switch left in the caller's environment would change what runs.
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_HANG_TESTS \
  PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE PALLADION_GPU_COST PALLADION_BATTERY_EXECUTORS \
  MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE
for name in $(compgen -e); do case "$name" in GTEST_*) unset "$name" ;; esac; done

rc=0
# A filter, so that the battery script adds no cost run (these binaries have none of its cases).
GTEST_FILTER='OutputKindsGpu.*:FusedOutputsGpu.*:MixGpu.*' cpp/gpu/testkit/run_battery.sh "$bins/pld_loop_output_gpu_test" "$out/kinds" \
  --gtest_fail_if_no_test_selected 2>&1 | check_log gpu || rc=1
GTEST_FILTER='RasterOutputsGpu.*' cpp/gpu/testkit/run_battery.sh "$bins/../view3d/pld_view3d_raster_gpu_test" "$out/raster" \
  --gtest_fail_if_no_test_selected 2>&1 | check_log gpu || rc=1
GTEST_FILTER='OutputBaseline.*' PALLADION_BATTERY_EXECUTORS="$native" \
  cpp/gpu/testkit/run_battery.sh "$bins/pld_loop_output_baseline_test" "$out/baseline" \
  --gtest_fail_if_no_test_selected 2>&1 | check_log baseline || rc=1
exit "$rc"
