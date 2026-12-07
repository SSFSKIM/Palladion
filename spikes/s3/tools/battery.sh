#!/bin/bash
# The correctness battery for one backend and one shader path, run from the directory that holds w3d.bin:
#   battery.sh <s3 binary> <backend> <shader dir> <shader variant> <run dir> [techniques]
# Fixtures with every technique, then W-3d frame 60 (one shutter step, 1080p) with every technique, dumped raw,
# and each technique compared with plain peeling.
BIN=$1; BACKEND=$2; SHADERS=$3; VARIANT=$4; RUN=$5; TECHS=${6:-peel,peelkey,abuf,abufpix,dual}
mkdir -p "$RUN"
echo "== fixtures ($BACKEND, $VARIANT)"
$BIN fixtures --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --technique $TECHS 2>&1 | grep -E 'backend=|FIXTURE|errors=|rror|missing' | grep -v 'renderer\] dual' \
  | sed -E -e 's/^FIXTURE (f12 +technique=[a-z+]+ +[A-Z]+)  (pixels[^|]*\|[^|]*)\| entity mismatches: ([0-9]+).*bands ([0-9]+) nodes ([0-9]+).*/\1 \2| entity mismatches \3 | bands \4 nodes \5/' \
           -e 's/^FIXTURE ([a-z0-9-]+ +technique=[a-z+]+ +[A-Z]+)  x=.*x=(960|1800): expected ([0-9.]+) \(code ([0-9]+)\), got code ([0-9.]+).*/\1 expected \3 (code \4) got code \5/' | cut -c1-230
echo "== W-3d frame 60 ($BACKEND, $VARIANT)"
for t in ${TECHS//,/ }; do
  $BIN render --backend $BACKEND --shader-dir $SHADERS --shaders $VARIANT --list w3d.bin --technique $t --steps 1 --frames 60:1:1 --out $RUN --dump-raw --keep-float --tag $VARIANT 2>&1 \
    | grep -E '^\{|FAILED|rror' | sed -E 's/.*"technique":"([a-z+]+)".*"gpuMs":([0-9.]+).*"layers":([0-9]+),"maxDepthComplexity":([0-9]+).*"edgePixels":([0-9]+).*"abufNodes":([0-9]+),"abufBands":([0-9]+).*"errors":([0-9]+),"imageHash":"([0-9a-f]+)","entityHash":"([0-9a-f]+)".*/\1: gpuMs=\2 layers=\3 depthComplexity=\4 unresolvedPixels=\5 abufNodes=\6 bands=\7 errors=\8 image=\9/' | cut -c1-300
done
NAME=$BACKEND; [ $BACKEND = metal ] && NAME=metal4
for t in ${TECHS//,/ }; do
  [ $t = peel ] && continue
  [ -f $RUN/${VARIANT}_${NAME}_${t}_f060.rgba8 ] || continue
  $BIN diff --a $RUN/${VARIANT}_${NAME}_peel_f060 --b $RUN/${VARIANT}_${NAME}_${t}_f060 --size 1920x1080 | awk 'NR<=4 || $5!="over1=0"' | cut -c1-200
done
