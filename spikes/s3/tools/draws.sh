#!/bin/bash
# Draws workstream: the timed many-draw matrix and the W-3d recording times for one backend, run from the
# directory that holds w3d.bin. $LOCK is the machine's measurement-lock prefix (see timing.sh).
#   draws.sh <s3 binary> <backend> <shader dir> <variant> [blocks] [counts] [modes]
# blocks: bench (the matrix: every mode at every draw count), w3d (recording time of W-3d, every technique).
BIN=$1; BACKEND=$2; SHADERS=$3; VARIANT=$4; BLOCKS=${5:-bench,w3d}; COUNTS=${6:-1000,10000,100000}; MODES=${7:-table,tableubo,push,group,bindless,grouptex}
TECHS=${TECHS:-peel,peelkey,abuf,abufpix,dual}
for b in ${BLOCKS//,/ }; do
  case $b in
    bench)
      for n in ${COUNTS//,/ }; do
        f=30; [ $n -ge 100000 ] && f=20
        for m in ${MODES//,/ }; do
          $LOCK $BIN draws bench --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --no-validation --mode $m --draws $n --frames $f --repeat 4 2>&1 \
            | grep -E 'SUMMARY|UNSUPPORTED|FAILED|rror' | sed -E 's/ \| wallMs[^|]*//' | cut -c1-330
        done
      done ;;
    w3d)
      for t in ${TECHS//,/ }; do
        $LOCK $BIN draws w3d --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --no-validation --list w3d.bin --technique $t --steps 1 --frames 0:12:10 --repeat 3 2>&1 | grep -E 'W3D|rror|fail' | cut -c1-400
        $LOCK $BIN draws w3d --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --no-validation --list w3d.bin --technique $t --steps 8 --frames 5:3:40 --repeat 2 2>&1 | grep -E 'W3D|rror|fail' | cut -c1-400
      done ;;
  esac
done
