#!/bin/bash
# master.sh NAME [SIZE]: the film of a package that a still already made in ~/p3/engine/NAME
B=~/c1/${BUILD:-p3-simulation}; export PALLADION_BLOB_ROOT=$HOME/p3/engine/blobs PALLADION_RUNTIME_DIR=/tmp/p3r PALLADION_DAEMON_IDLE_EXIT=60; O=~/p3/engine/$1; cd $B; mkdir -p -m 700 /tmp/p3r
time tools/env build/release/bin/palladion master $(ls $O/*.out/*.pldn | head -1) --size ${2:-1920x1080} --shutter-angle 180 --out $O/$1.mp4 2>&1 | cut -c1-400 | tail -12
