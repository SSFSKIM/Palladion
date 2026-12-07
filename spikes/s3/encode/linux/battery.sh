#!/bin/bash
# Correctness battery of the encode paths on the L4 (validation + synchronization validation on, every output decoded
# with FFmpeg and compared frame by frame with its source). Run from ~/<S3_L4_DIR>/runs:  battery.sh [size] [paths] [codecs]
# Env: SOURCES (cheap | w3d | "cheap w3d"), FRAMES, SESSIONS, STATS (JSON-lines file every run appends to), EXTRA.
D="$(cd "$(dirname "$0")/../../.." && pwd)"
BIN=$D/build/encode/linux/s3enc
SIZE=${1:-1920x1080}; PATHS=${2:-rb-rgba,rb-nv12,zc-rgba,zc-nv12,zc-nv12:semdefault,zc-nv12:cpu,zc-nv12:none,vv}; CODECS=${3:-hevc,av1}
COMMON="--shader-dir $D/out --list $HOME/s3/w3d.bin --size $SIZE --verify --sessions ${SESSIONS:-1} ${STATS:+--stats $STATS} ${EXTRA}"
for c in ${CODECS//,/ }; do
  Q=22; [ $c = av1 ] && Q=96
  for p in ${PATHS//,/ }; do
    P=${p%%:*}; S=sem; [[ $p == *:* ]] && S=${p#*:}
    for src in ${SOURCES:-cheap}; do
      ext=hevc; [ $c = av1 ] && ext=ivf
      timeout 600 $BIN --path $P --sync $S --codec $c --qp $Q --source $src --frames ${FRAMES:-60} --repeat 2 --distinct 12 $COMMON --out bat.$ext > bat.log 2>&1
      rc=$?
      grep -E '^VERIFY' bat.log | sed -E "s/^VERIFY path=[^ ]+ codec=[^ ]+ /[$c $p $src rc=$rc] /; s/\$/ $(grep -oE 'errors=[0-9]+' bat.log | head -1)/"
      grep -qE '^VERIFY' bat.log || echo "[$c $p $src rc=$rc] no VERIFY line"
      grep -E 'validation error|\[verify\]|failed' bat.log | head -3 | cut -c1-300
      rm -f bat.$ext bat.s*.$ext
    done
  done
done
