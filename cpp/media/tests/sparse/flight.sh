#!/usr/bin/env bash
# Linux tools/env; a private single-step, software-only film comparison.
set -euo pipefail
bin=build/release/bin/pld-sparse-video
: "${PQ_MVT_DIR:?directory with both Flight packages}"
(
    cd "$PQ_MVT_DIR"
    sha256sum -c - <<'HASH'
79abeeb24f49aa8bfb8c8f32eaebe730813ed6268615728bd19c45548ef06367  illustration.pldn
cafb06293469c89429c8606818669d49b97a25572ae9e4f23435126a62c05a8e  illustration-edit.pldn
HASH
)
case "${1:?executor}" in
  trace-apple|trace-vulkan)
    PALLADION_REQUIRE_GPU=1 PALLADION_GPU_EXECUTOR="$1" "$bin" --gtest_filter=JoinedFile.Flight ;;
  lavapipe)
    out=${2:?fresh output directory}
    export PALLADION_BATTERY_EXECUTORS=lavapipe GTEST_FILTER=JoinedFile.Flight LP_NUM_THREADS=2
    unset PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_COST \
          PALLADION_GPU_HANG_TESTS PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE
    cpp/gpu/testkit/run_battery.sh "$bin" "$out"
    grep -q 'testcase name="Flight".*result="completed"' "$out/lavapipe-run1.xml" ;;
  *) exit 2 ;;
esac
