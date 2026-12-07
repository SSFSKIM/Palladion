#!/bin/bash
# rhi-caps timed comparisons. Runs one locked `s3 render` per (technique, variant) and prints its SUMMARY and phase lines.
#   rhi_timing.sh <s3 binary> <backend> <shader dir> <list> <stats file> "<techniques>" "<variant args>|<variant args>|..." [render args...]
# Variants are separated by '|'; each is a set of extra flags (for example "--sync full|--sync derived").
# $LOCK is the lock prefix ("flock ~/locks/measure" on the L4, "~/.local/share/palladion-spikes/measure" on the Mac).
BIN=$1; BACKEND=$2; SHADERS=$3; LIST=$4; STATS=$5; TECHS=$6; VARIANTS=$7; shift 7
IFS='|' read -ra VS <<< "$VARIANTS"
for t in ${TECHS//,/ }; do
  for v in "${VS[@]}"; do
    tag="$t $(echo $v | tr -s ' ' | sed 's/--//g')"
    $LOCK $BIN render --backend $BACKEND --shader-dir $SHADERS --no-validation --list $LIST --technique $t --stats $STATS --tag "$tag" $v "$@" 2>&1 \
      | grep -E '^SUMMARY|^  phase|RENDER FAILED|OVERFLOW|error\]|^THROUGHPUT' | sed -e "s/^/[$tag] /" | cut -c1-220
  done
done
