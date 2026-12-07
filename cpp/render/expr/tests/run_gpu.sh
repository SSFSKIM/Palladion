#!/usr/bin/env bash
# K8's GPU tests on every backend this host has: one process per backend, each under its validation, zero backend
# errors, results (JSON lines) under <out>/<backend>/. Run from the checkout root inside tools/env.
#   cpp/render/expr/tests/run_gpu.sh <out> [build preset]
set -euo pipefail
out="${1:?usage: run_gpu.sh <out> [preset]}"
bin="build/${2:-release}/cpp/render/expr/pld_render_expr_gpu_test"
export PALLADION_REQUIRE_GPU=1
rc=0
if [ "$(uname -s)" = Darwin ]; then
  # Metal reads its validation switches when the process starts. Under shader validation the Metal pipeline cache is
  # off, so every kernel compiles cold here.
  MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert "$bin" --backend metal --out "$out" || rc=1
  # Vulkan on macOS is KosmicKrisp, the pre-flight driver (C1 FD2): correctness only, never timing.
  VK_DRIVER_FILES="$PALLADION_KOSMICKRISP_ICD" "$bin" --backend vulkan --out "$out" || rc=1
else
  "$bin" --backend vulkan --out "$out" || rc=1
fi
exit "$rc"
