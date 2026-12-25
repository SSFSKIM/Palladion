#!/bin/bash
# On a build machine, once: a Python and Embree of the study's own, under ~/3d-glow.
set -e
mkdir -p ~/3d-glow/dep ~/3d-glow/code ~/3d-glow/out && cd ~/3d-glow
UV=$(ls ~/.local/share/palladion-deps/linux-x86_64/tools/uv-*/uv | head -1)
export UV_CACHE_DIR=~/3d-glow/uvcache
[ -d venv ] || $UV venv -q --python 3.12 venv
$UV pip install -q --python venv/bin/python numpy scipy scikit-image pillow
[ -d dep/include ] || curl -sL https://github.com/RenderKit/embree/releases/download/v4.4.0/embree-4.4.0.x86_64.linux.tar.gz | tar xz -C dep
