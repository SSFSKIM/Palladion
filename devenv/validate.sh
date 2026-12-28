#!/usr/bin/env bash
set -euo pipefail

tools/env --program-path >/dev/null
if [[ $(uname -s) == Linux ]]; then
  tools/bootstrap --require-extra cpu-vulkan
  ffmpeg -version >/dev/null
  ffprobe -version >/dev/null
fi
tools/env cargo --version
tools/env cmake --version
tools/env pytest -q tools/tests/test_env.py tools/tests/test_bootstrap.py
