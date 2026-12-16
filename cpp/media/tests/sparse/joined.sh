#!/usr/bin/env bash
# Private Linux CPU host only; no native GPU. Run inside tools/env.
set -euo pipefail
arm=${1:?trace-apple, trace-vulkan or lavapipe}
bin=build/release/bin/pld-sparse-video
: "${PQ_MVT_DIR:?folder of native one-step PDLs}"
(
  cd "$PQ_MVT_DIR"
  sha256sum -c - <<'HASH'
29caaa025c65c27315dca68c87ba0d8c8762bde4e97fe2f67b08b656f38666d0  1139-1080.pdl
7716807ef7b9230725d870ca7c30aae172b1b211a9b4e6438ddd121c3e120a58  1139-2160.pdl
dbb4c9be81400ba0260961b07ec64f904b6610646bf0c42a04a328fffb8e4372  1198-1080.pdl
40bfddcd09b4b907335a6bcb62b81cec2ff57c3aa9f1491dca6ffc4014efc42c  1198-2160.pdl
HASH
)
case "$arm" in
  trace-apple|trace-vulkan)
    PALLADION_REQUIRE_GPU=1 PALLADION_GPU_EXECUTOR="$arm" "$bin" --gtest_filter=JoinedVideo.Mvt ;;
  lavapipe)
    out=${2:?new private artifact directory}
    export PALLADION_BATTERY_EXECUTORS=lavapipe GTEST_FILTER=JoinedVideo.Mvt LP_NUM_THREADS=2
    unset PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_COST \
          PALLADION_GPU_HANG_TESTS PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE
    cpp/gpu/testkit/run_battery.sh "$bin" "$out"
    grep -q 'testcase name="Mvt".*result="completed"' "$out/lavapipe-run1.xml" ;;
  *) echo "unsupported executor: $arm" >&2; exit 2 ;;
esac
