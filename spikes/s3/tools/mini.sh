#!/bin/bash
# Sync sources and the Mac-built shader output to the M2 Pro (ssh mini), build the Metal-only binaries there and
# run "$@" in the remote directory (S3_MINI_DIR, default s3-apple-tile). Shaders are compiled on this Mac: the
# Metal backend takes MSL text, so the same files run on both machines. w3d.bin must already be in the directory.
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
DIR=${S3_MINI_DIR:-s3-apple-tile}
OUT=${S3_OUT:-out}
ssh mini "mkdir -p ~/$DIR/src ~/$DIR/out"
rsync -a --delete --exclude .DS_Store "$HERE/" mini:$DIR/src/
rsync -a --delete "$HOME/.local/share/palladion-s3/$OUT/metal" mini:$DIR/out/
ssh mini "export PATH=/opt/homebrew/bin:\$PATH; cd ~/$DIR && cmake -S src -B build -G Ninja -DS3_VULKAN=OFF -DS3_METAL=ON > cmake.log 2>&1 && ninja -C build 2>&1 | grep -E 'error|FAILED|ninja: build stopped' -A6 | head -40; $*"
