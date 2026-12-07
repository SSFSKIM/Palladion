#!/bin/bash
# Sync the spike to a Linux Vulkan machine (ssh $S3_L4_HOST, default palladion-l4, the reference machine), build shaders and
# binaries there, then run "$@". S3_L4_DIR names the directory under ~ on that host (default s3); parallel worktrees use
# their own. The host needs the LunarG SDK in ~/sdk/1.4.363.1 and g++-14.
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
D=${S3_L4_DIR:-s3}
H=${S3_L4_HOST:-palladion-l4}
ssh $H "mkdir -p ~/$D/src"
rsync -a --delete --exclude out "$HERE"/ $H:$D/src/
ssh $H "source ~/sdk/1.4.363.1/setup-env.sh; export PATH=\$HOME/s3/dawn/bin:\$HOME/.cargo/bin:\$PATH; cd ~/$D && python3 src/tools/build_shaders.py src/shaders out ${S3_SHADER_ARGS:---only spirv} | grep -v 'E41017\|sh_paint\|^ *|\|^ *-->\|^\$' | tail -3 && cmake -S src -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-14 -DS3_METAL=OFF \$S3_CMAKE_ARGS > cmake.log 2>&1 && ninja -C build 2>&1 | grep -E 'error|warning: unused|FAILED|ninja: build stopped' | head -30; $*"
