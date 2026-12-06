#!/bin/bash
# Build shaders and binaries on the Mac into ~/.local/share/palladion-s3/{out,build}, then run "$@" from there.
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
source "$HOME/.local/share/palladion-s3/env.sh"
cd "$S3_HOME"
python3 "$HERE/tools/build_shaders.py" "$HERE/shaders" out ${S3_SHADER_ARGS} | tail -4
cmake -S "$HERE" -B build -G Ninja -DS3_WEBGPU=${S3_WEBGPU:-OFF} -DS3_METAL=${S3_METAL:-ON} -DDAWN_DIR="$DAWN_DIR" $S3_CMAKE_ARGS > cmake.log 2>&1 || { tail -20 cmake.log; exit 1; }
ninja -C build 2>&1 | grep -E 'error|FAILED|ninja: build stopped|warning: unused' -A6 | head -60
"$@"
