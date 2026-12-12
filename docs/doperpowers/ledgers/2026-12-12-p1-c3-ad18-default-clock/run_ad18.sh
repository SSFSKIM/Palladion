#!/bin/bash
# AD18: one owner play through the pinned release, niced, without network, in its own box on palladion-cpu.
#   run_ad18.sh VIDEO MODULE SCENE PLAY LINE MODE TAG
set -euo pipefail
VIDEO=$1 MODULE=$2 SCENE=$3 PLAY=$4 LINE=$5 MODE=$6 TAG=$7
H=$HOME/c1/c3-v10-ad18
V=$HOME/c1/c3-v10-suspension
PY=$V/env/bin/python
BOX=$H/box/$TAG-$MODE
rm -rf "$BOX"; mkdir -p "$BOX/home" "$BOX/tmp" "$H/out"
"$PY" -I -B "$H/ad18_shadow.py" "$V/ref/$VIDEO/source" "$BOX" >/dev/null
env -i PATH="$V/.TinyTeX/bin/x86_64-linux:/usr/bin:/bin" HOME="$BOX/home" TMPDIR="$BOX/tmp" LANG=C.UTF-8 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
    nice -n 19 unshare -rn "$PY" -I -B "$H/ad18_play.py" "$BOX/work" "$MODULE" "$SCENE" "$PLAY" "$LINE" "$MODE" "$H/out" "$TAG"
