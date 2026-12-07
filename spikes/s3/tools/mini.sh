#!/bin/bash
# Sync the spike and its Metal shaders (compiled on this Mac by mac.sh, which needs slangc) to the Apple M2 Pro
# (ssh ${S3_MINI_HOST:-mini}), build the Metal-only binary there with cmake/ninja, then run "$@" in ~/$S3_MINI_DIR.
# Needs w3d.bin in ~/$S3_MINI_DIR (copied on the first run). S3_OUT names the Mac shader dir (default out).
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
H=${S3_MINI_HOST:-mini}; D=${S3_MINI_DIR:-s3-gen-transp}; OUT=${S3_OUT:-out}
S3_HOME=${S3_HOME:-$HOME/.local/share/palladion-s3}
ssh $H "mkdir -p ~/$D/src ~/$D/out"
rsync -a --delete --exclude out "$HERE"/ $H:$D/src/
rsync -a --delete "$S3_HOME/$OUT/metal" $H:$D/out/
ssh $H "test -f ~/$D/w3d.bin" || rsync -a "$S3_HOME/w3d.bin" $H:$D/
ssh $H "cd ~/$D && cmake -S src -B build -G Ninja -DS3_VULKAN=OFF -DS3_METAL=ON > cmake.log 2>&1 && ninja -C build 2>&1 | grep -E 'error|FAILED|ninja: build stopped' | head -20; $*"
