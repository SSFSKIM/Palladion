#!/usr/bin/env bash
# The RHI conformance battery on every backend this host has (gates K2.a, K2.b, K2.c): one process per backend (and per
# Metal shader route), each under its validation, frames and manifests under <out>/<backend>/. Run from the checkout
# root inside tools/env.
#   cpp/rhi/tests/battery/run_battery.sh <out> [build preset]
# GTEST_FILTER, when set, picks the cases on every backend (rhi-fuzz).
set -euo pipefail
out="${1:?usage: run_battery.sh <out> [preset]}"
bin="build/${2:-release}/cpp/rhi/tests/battery/pld_rhi_battery"
export PALLADION_REQUIRE_GPU=1
# The on-demand hang test (the rhi-gpu-hang job) never runs here, whatever the environment: it can stall the GPU.
unset PALLADION_GPU_HANG_TESTS
picked="${GTEST_FILTER:-}"
case "${picked:-*}" in
  *-*) export GTEST_FILTER="${picked:-*}:GpuHang.*" ;;
  *) export GTEST_FILTER="${picked:-*}-GpuHang.*" ;;
esac
rc=0
if [ "$(uname -s)" = Darwin ]; then
  # Metal reads its validation switches when the process starts.
  MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert "$bin" --backend metal --out "$out" || rc=1
  # The pipeline cache is off under Metal shader validation (an archive of instrumented pipelines does not load
  # again), so its case runs again under the debug layer alone: API validation on, shader validation off. Not when a
  # GTEST_FILTER picks the cases (rhi-fuzz).
  if [ -z "$picked" ]; then
    MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert PALLADION_REQUIRE_PIPELINE_CACHE=1 "$bin" --backend metal \
      --api-validation-only --gtest_filter='PipelineCache.*' || rc=1
  fi
  # Root I6's fallback route to Metal: every module through SPIRV-Cross.
  MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert "$bin" --backend metal --spirv-cross \
    --out "$out" || rc=1
  # Vulkan on macOS is KosmicKrisp, the pre-flight driver (C1 FD2).
  VK_DRIVER_FILES="$PALLADION_KOSMICKRISP_ICD" "$bin" --backend vulkan --out "$out" || rc=1
else
  # Linux is the L4, which has a copy queue and exports memory to CUDA: its copy-queue and hand-off cases must run,
  # not skip.
  PALLADION_REQUIRE_COPY_QUEUE=1 PALLADION_REQUIRE_HANDOFF=1 "$bin" --backend vulkan --out "$out" || rc=1
fi
exit "$rc"
