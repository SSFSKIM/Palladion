#!/usr/bin/env bash
# Linux tools/env; a private single-step, software-only film comparison.
set -euo pipefail
bin=build/release/bin/pld-sparse-video
: "${PQ_MVT_DIR:?directory with both Flight packages}"
(
    cd "$PQ_MVT_DIR"
    case "${PQ_SCREEN-}" in
      recap)
        sha256sum -c - <<'HASH'
e67fae9f9ca49a90f111b467a21e3f7be3d57051a6ccb48a0e2612260051c0a6  recap.pldn
ef9f47b3d5ac5e3bd64433bcf2056d45de76eb6b64601e77a6b07c4fe561780a  recap-edit.pldn
HASH
        ;;
      physics|physics-order)
        sha256sum -c - <<'HASH'
473f001cb25ed8c5a7315d7d8c3e78bcc8fc6b1401201f0b9f173ca5fa08148c  physics.pldn
b6b1df00d018c6dfdd33995412ade118e597882780958c1c165e876e8a769f74  physics-edit.pldn
HASH
        ;;
      ""|illustration) sha256sum -c - <<'HASH'
79abeeb24f49aa8bfb8c8f32eaebe730813ed6268615728bd19c45548ef06367  illustration.pldn
cafb06293469c89429c8606818669d49b97a25572ae9e4f23435126a62c05a8e  illustration-edit.pldn
HASH
        ;;
      *) exit 2 ;;
    esac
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
