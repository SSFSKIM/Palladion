#!/usr/bin/env bash
# encode-check (C1 FD12): every sink's stream decoded and compared with its sources, with one and three frames in
# flight, and the negative controls, on this host's hardware encoder under the backend's validation with zero backend
# errors. Results under <out>/<backend>/. Run from the checkout root inside tools/env (which puts the pinned ffmpeg and
# ffprobe on PATH).
#   cpp/media/tests/run_encode_check.sh <out> [build preset]
set -euo pipefail
out="${1:?usage: run_encode_check.sh <out> [preset]}"
bin="build/${2:-release}/cpp/media/pld_media_gpu_test"
export PALLADION_REQUIRE_GPU=1 PALLADION_REQUIRE_HARDWARE_ENCODER=1
if [ "$(uname -s)" = Darwin ]; then
  # Metal reads its validation switches when the process starts.
  MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert "$bin" --backend metal --out "$out"
else
  "$bin" --backend vulkan --out "$out"
fi
