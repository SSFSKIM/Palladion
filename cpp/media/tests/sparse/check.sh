#!/usr/bin/env bash
set -euo pipefail
case "${PALLADION_GATE_HOST-}" in
  mac) arm=metal ;;
  l4) arm=vulkan ;;
  *) echo 'n4-sparse-video: mac or l4 only' >&2; exit 2 ;;
esac
out=${1:?artifacts}
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY \
      PALLADION_GPU_HANG_TESTS PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE PALLADION_GPU_COST \
      GTEST_TOTAL_SHARDS GTEST_SHARD_INDEX GTEST_SHARD_STATUS_FILE GTEST_REPEAT
mkdir -p "$out"
PALLADION_BATTERY_EXECUTORS="$arm" GTEST_FILTER=SparseVideo.* \
    cpp/gpu/testkit/run_battery.sh build/release/bin/pld-sparse-video "$out" | tee "$out/compare.txt"
grep -Fxq 'production RHI: both layouts equal fresh on 13 frames, validated' "$out/compare.txt"
grep -Fxq 'production RHI: NV12 scatter equal fresh on 11 requests after 3 cold starts, validated' "$out/compare.txt"
