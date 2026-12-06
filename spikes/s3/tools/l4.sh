#!/bin/bash
# Sync the spike to the Linux reference machine (ssh palladion-l4), build shaders and binaries there, then run "$@".
# S3_L4_DIR names the directory under ~ on the L4 (default s3); parallel worktrees use their own.
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
D=${S3_L4_DIR:-s3}
ssh palladion-l4 "mkdir -p ~/$D/src"
rsync -a --delete --exclude out "$HERE"/ palladion-l4:$D/src/
ssh palladion-l4 "source ~/sdk/1.4.363.1/setup-env.sh; export PATH=\$HOME/s3/dawn/bin:\$HOME/.cargo/bin:\$PATH; cd ~/$D && python3 src/tools/build_shaders.py src/shaders out ${S3_SHADER_ARGS:---only spirv} | grep -v 'E41017\|sh_paint\|^ *|\|^ *-->\|^\$' | tail -3 && cmake -S src -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-14 -DS3_METAL=OFF \$S3_CMAKE_ARGS > cmake.log 2>&1 && ninja -C build 2>&1 | grep -E 'error|warning: unused|FAILED|ninja: build stopped' | head -30; $*"
