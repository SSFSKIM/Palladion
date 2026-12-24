#!/bin/bash
# From the checkout, with the packages in pk/ and a runtime directory rt/.  rows.sh SCENE:FIRST COUNT SWITCH V1,V2.. RATES PASSES STEPS... : at both sizes, off and each value in turn, RATES times; then the passes
export PALLADION_RUNTIME_DIR=$PWD/rt
sp=$1 n=$2 sw=$3 vs="off ${4//,/ }" rates=$5 np=$6; shift 6; s=${sp%:*}; f=${sp#*:}
one() { # mode count w h steps value
  local set=PLD_NONE=1; [ $6 != off ] && set=$sw=$6
  local out; out=$(env $set PASS=1 tools/env build/release/bin/pld-frame-stages $1 pk/$s.pldn $f $2 $3 $4 $5 2> err.txt) || { echo "{\"failed\":\"$s $sw $6 $1 $3 $5 $(grep -v UNSEEN err.txt | tail -1 | tr -d '"' | cut -c1-200)\"}"; return; }
  echo "{\"scene\":\"$s\",\"switch\":\"$sw\",\"on\":\"$6\",\"load\":\"$(cut -d' ' -f1 /proc/loadavg)\",\"mhz\":\"$(nvidia-smi --query-gpu=clocks.sm --format=csv,noheader,nounits)\",${out#\{}" | sed -E 's/"threads":\[[^]]*\],?//'; }
for st in "$@"; do for size in "1920 1080" "3840 2160"; do
  for ((r=0;r<rates;r++)); do for v in $vs; do one rate $n $size $st $v; done; done
  for ((r=0;r<np;r++)); do for v in $vs; do one passes 48 $size $st $v; done; done
done; done
