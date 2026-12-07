#!/bin/bash
# Timed half-precision shading against binary32 for the A-buffer build (W-3d 1080p, 1 step, frames 0:12:10, 4 repeats,
# the first discarded), run from the directory that holds w3d.bin:
#   time_half.sh <s3 binary> <backend> <shader dir> <w3d.bin> <stats.jsonl> <fh|hf> [techniques]
# $LOCK prefixes every run ("flock ~/locks/measure" on the L4, "~/.local/share/palladion-spikes/measure" on the Mac,
# "~/locks/measure probes/idle.sh" on mini). fh runs binary32 first, hf half first; probes/paired.py compares the runs frame by frame.
BIN=$1; BACKEND=$2; SH=$3; W=$4; ST=$5; ORDER=$6; TECHS=${7:-abuf,abufpix}
run() { $LOCK $BIN render --backend $BACKEND --shader-dir $SH --no-validation --list $W --technique $1 --size 1920x1080 --steps 1 --frames 0:12:10 --repeat 4 --stats $ST --tag $2 $3 2>&1 \
          | grep -E 'SUMMARY|phase peel' | sed "s/^/[$1 $2] /" | sed -E 's/\| wallMs.*//'; }
for t in ${TECHS//,/ }; do
  if [ "$ORDER" = fh ]; then run $t f32; run $t half --half; else run $t half --half; run $t f32; fi
done
