#!/bin/bash
# on the card's machine: shot5_engine_draw.sh <version> <frames...>   one frame at a time; a frame that is there already stays
. ~/.local/share/palladion/nvidia/env.sh
cd ~/cin3d/s5eng; export PALLADION_BLOB_ROOT=$PWD/blobs PALLADION_DAEMON=$PWD/${BIN:-bin}/palladiond PALLADION_RUNTIME_DIR=/tmp/cin3d-s5-l PALLADION_CACHE_DIR=$PWD/cache PALLADION_DAEMON_IDLE_EXIT=25; mkdir -p -m700 $PALLADION_RUNTIME_DIR
O=$1; shift; mkdir -p out/$O; for f in "$@"; do g=$(printf %04d $f); [ -n "$KEEP" ] && [ -s out/$O/$g.jpg ] && continue
 for i in 1 2 3; do s=$(date +%s%N); nice -n 5 taskset -c 0-2 ${BIN:-bin}/palladion frame pk/$O/shot5_engine.pldn --preset master-1080p --frame $f --png out/$O/tmp$g.png --no-cache --shutter-steps ${STEPS:-1} --json > out/$O/last.json 2>> out/$O/err.log && break; echo again $f; tail -2 out/$O/err.log | cut -c1-500; done
 mv out/$O/tmp$g.png out/$O/$g.png && echo $f $(( ($(date +%s%N) - s) / 1000000 )) ms; done
