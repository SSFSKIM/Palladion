#!/usr/bin/env bash
set -euo pipefail

tools/env --program-path >/dev/null
if [[ $(uname -s) == Linux ]]; then
  tools/bootstrap --require-extra cpu-vulkan
  ffmpeg -version >/dev/null
  ffprobe -version >/dev/null
  tools/env bash -c 'VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD vulkaninfo --summary' 2>/dev/null | grep llvmpipe
fi
# A missing Rust pin is reported here, not installed.
tools/env env RUSTUP_AUTO_INSTALL=0 cargo --version
tools/env cmake --version
tools/env pytest -q tools/tests/test_env.py tools/tests/test_bootstrap.py
