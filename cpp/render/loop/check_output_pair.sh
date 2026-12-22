#!/usr/bin/env bash
# Test-only: validate every writer before the isolated output-node timing.
set -euo pipefail
[[ ${PALLADION_GATE_HOST-} == l4 ]]
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_HANG_TESTS \
  PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE PALLADION_GPU_COST PALLADION_GPU_MUTATIONS PALLADION_OUTPUT_PAIR
for name in $(compgen -e); do
  case "$name" in
    VK_LAYER_PATH|VK_ADD_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$name" ;;
  esac
done
mkdir -p "$2/cost"
GTEST_FILTER=OutputPair.Validated PALLADION_BATTERY_EXECUTORS=vulkan PALLADION_REQUIRE_GPU=1 \
  cpp/gpu/testkit/run_battery.sh "$1" "$2/check" --gtest_repeat=1 --gtest_fail_if_no_test_selected 2>&1 | tee "$2/check.log"
grep -Fq '[       OK ] OutputPair.Validated ' "$2/check.log"
sleep 2  # let the last utilization sample expire
tools/measure --quiet-gpu env PALLADION_GPU_EXECUTOR=vulkan PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 \
  PALLADION_OUTPUT_PAIR=1 PALLADION_GPU_ARTIFACTS="$2/cost" "$1" --gtest_filter=OutputPair.Timed \
  --gtest_repeat=1 --gtest_fail_if_no_test_selected 2>&1 | tee "$2/cost.log"
grep -Fq '[       OK ] OutputPair.Timed ' "$2/cost.log"
[[ $(grep -c '^outputScale ' "$2/cost.log") == 196 ]]  # 7 sizes x 2 pictures x 14 rotations
