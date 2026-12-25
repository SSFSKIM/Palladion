#!/bin/bash
# on the card's machine: shot5_engine_clip.sh <version> [first last]   every frame that isn't there yet, one at a time, then clips' mp4. Start it detached.
cd ~/cin3d/s5eng; O=$1; A=${2:-0}; Z=${3:-167}; mkdir -p out/$O/full; FF=$(ls ~/cin3d/venv/lib/python3*/site-packages/imageio_ffmpeg/binaries/ffmpeg-linux* | head -1); S=$(date +%s)
. ~/.local/share/palladion/nvidia/env.sh; export PALLADION_BLOB_ROOT=$PWD/blobs PALLADION_DAEMON=$PWD/${BIN:-bin}/palladiond PALLADION_RUNTIME_DIR=/tmp/cin3d-s5-l PALLADION_CACHE_DIR=$PWD/cache PALLADION_DAEMON_IDLE_EXIT=25; mkdir -p -m700 $PALLADION_RUNTIME_DIR
[ -n "$FRESH" ] && rm -f out/$O/full/*.png; n=0
for f in $(seq $A $Z); do g=$(printf %04d $f); [ -s out/$O/full/$g.png ] && continue; n=$((n + 1))
 for i in 1 2 3; do nice -n 5 taskset -c 0-2 ${BIN:-bin}/palladion frame pk/$O/shot5_engine.pldn --preset master-1080p --frame $f --png out/$O/tmpc$g.png --no-cache --shutter-steps 1 > /dev/null 2>> out/$O/clip.err && break; echo again $f; done; mv out/$O/tmpc$g.png out/$O/full/$g.png; done
E=$(date +%s); echo "$O: $n frames in $((E - S)) s"; nice -n 5 $FF -y -loglevel error -framerate 24 -start_number $A -i out/$O/full/%04d.png -c:v libx264 -preset slow -crf ${CRF:-17} -pix_fmt yuv420p -threads 3 -color_primaries bt709 -color_trc bt709 -colorspace bt709 -vf scale=out_color_matrix=bt709 -movflags +faststart out/$O/clip.mp4 && ls -la out/$O/clip.mp4; echo CLIP DONE $O $(date -u)
