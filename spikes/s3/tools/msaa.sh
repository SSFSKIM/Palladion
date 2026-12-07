#!/bin/bash
# 8x multisampling against 4x (rhi-caps sub-workstream "msaa"). Run from the directory that holds the binary and the
# shader output; the 8x shaders come from tools/build_shaders.py --samples 8 (out/spirv8, out/metal8).
#   msaa.sh check <s3> <backend> <shader dir> <w3d.bin> <run dir>
#       correctness gate at 8x, under validation: fixtures; W-3d frame 60 (1 step, 1080p) at 4x and 8x with every exact
#       technique, dumped and diffed against plain peeling at the same count; 4x against 8x per technique; the 8x frame
#       hashed over five runs. Raw dumps are deleted at the end.
#   msaa.sh time <s3> <backend> <shader dir> <w3d.bin> <stats file> <blocks> [techniques]
#       timed runs, --no-validation, each one under $LOCK (the machine's measurement lock prefix); blocks: s1 (1 step,
#       frames 0:12:10, 4 repeats), s8 (8 steps, frames 5:6:20, 3 repeats); techniques default abufpix,peel.
MODE=$1; BIN=$2; BACKEND=$3; SHADERS=$4; LIST=$5
NAME=$BACKEND; [ $BACKEND = metal ] && NAME=metal4
fields() { grep -E '^\{|FAILED|rror|not available' | sed -E -e 's/.*"technique":"([a-z]+)".*"gpuMs":([0-9.]+).*"layers":([0-9]+),"maxDepthComplexity":([0-9]+).*"edgePixels":([0-9]+).*"abufNodes":([0-9]+),"abufBands":([0-9]+).*"errors":([0-9]+,"imageHash":"[0-9a-f]+","entityHash":"[0-9a-f]+"),"samples":([0-9]+).*/samples=\9 \1: gpuMs=\2 layers=\3 depthComplexity=\4 unresolvedPixels=\5 abufNodes=\6 bands=\7 errors=\8/' -e 's/,"imageHash":"/ image=/' -e 's/","entityHash":"/ entity=/' -e 's/"$//'; }
if [ "$MODE" = check ]; then
  RUN=$6; mkdir -p "$RUN"
  echo "== fixtures at 8x ($BACKEND)"
  $BIN fixtures --backend $BACKEND --shader-dir $SHADERS --samples 8 --technique peel,peelkey,abuf,abufpix 2>&1 | grep -E 'samples=|FIXTURE|errors=|rror|missing|not available' | cut -c1-330
  echo "== W-3d frame 60, 1 step, 1080p"
  for s in 4 8; do
    for t in peel peelkey abuf abufpix; do
      $BIN render --backend $BACKEND --shader-dir $SHADERS --samples $s --list $LIST --technique $t --steps 1 --frames 60:1:1 --out $RUN --dump-raw --keep-float --tag s$s 2>&1 | fields
    done
  done
  for s in 4 8; do
    for t in peelkey abuf abufpix; do
      echo "-- s$s: peel vs $t"
      $BIN diff --a $RUN/s${s}_${NAME}_peel_f060 --b $RUN/s${s}_${NAME}_${t}_f060 --size 1920x1080 | awk 'NR<=4 || $5!="over1=0"' | cut -c1-200
    done
  done
  for t in peel abufpix; do
    echo "-- $t: 4x vs 8x"
    $BIN diff --a $RUN/s4_${NAME}_${t}_f060 --b $RUN/s8_${NAME}_${t}_f060 --size 1920x1080 | head -4 | cut -c1-200
  done
  echo "== five runs at 8x, frame 60"
  for t in abufpix peel; do
    for i in 1 2 3 4 5; do $BIN render --backend $BACKEND --shader-dir $SHADERS --samples 8 --list $LIST --technique $t --steps 1 --frames 60:1:1 2>&1 | fields | grep -v MEMORY | sed -E 's/.*(samples=8 [a-z]+:).*(errors=[0-9]+ image=[0-9a-f]+ entity=[0-9a-f]+).*/\1 \2/'; done | sort | uniq -c
  done
  rm -f $RUN/*.rgba8 $RUN/*.entity $RUN/*.ow $RUN/*.s $RUN/*.edge
elif [ "$MODE" = time ]; then
  STATS=$6; BLOCKS=$7; TECHS=${8:-abufpix,peel}
  for b in ${BLOCKS//,/ }; do
    case $b in s1) A="--steps 1 --frames 0:12:10 --repeat 4" ;; s8) A="--steps 8 --frames 5:6:20 --repeat 3" ;; *) echo "unknown block $b"; continue ;; esac
    for t in ${TECHS//,/ }; do
      for s in 4 8; do
        $LOCK $BIN render --backend $BACKEND --shader-dir $SHADERS --samples $s --no-validation --list $LIST --technique $t --size 1920x1080 $A --stats $STATS --tag $b-s$s 2>&1 \
          | grep -E 'SUMMARY|phase |MEMORY|FAILED|OVERFLOW|rror|not available' | sed -e "s/^/[$b s$s] /" | cut -c1-260
      done
    done
  done
fi
