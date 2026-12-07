#!/bin/bash
# Sync the spike to the Apple M2 Pro (ssh mini), build the Metal binary there, then run "$@" in ~/$S3_MINI_DIR.
# The Metal shaders are compiled on this Mac (slangc is not installed on mini): build them first with mac.sh, whose
# $S3_HOME/$S3_OUT/metal is copied to ~/$S3_MINI_DIR/out/metal. w3d.bin is copied once.
# Needs cmake and ninja on mini (brew install cmake ninja).
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
D=${S3_MINI_DIR:-s3-rhi}
OUT="$HOME/.local/share/palladion-s3/${S3_OUT:-out}"
ssh mini "mkdir -p ~/$D/src ~/$D/out"
rsync -a --delete --exclude out "$HERE"/ mini:$D/src/
rsync -a --delete "$OUT/metal" mini:$D/out/
ssh mini "test -f ~/$D/w3d.bin" || rsync -a "$HOME/.local/share/palladion-s3/w3d.bin" mini:$D/
ssh mini "export PATH=/opt/homebrew/bin:\$PATH; cd ~/$D && cmake -S src -B build -G Ninja -DS3_VULKAN=OFF -DS3_METAL=ON \$S3_CMAKE_ARGS > cmake.log 2>&1 && ninja -C build 2>&1 | grep -E 'error|FAILED|ninja: build stopped' -A6 | head -40; $*"
