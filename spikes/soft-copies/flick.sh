#!/bin/bash
# flick.sh FRAMES FORMS CASE...: on palladion-l4-spot, consecutive frames of the cases and what flickers in them
cd "$(dirname "$0")"; P=$(cat py); F=$1; f=$2; shift 2
for n in "$@"; do C=$n-1920; for k in $(seq 1 $((F - 1))); do C=$C,${n}f$k-1920; done; for k in $(seq 1 $((F - 1))); do for s in ns; do [ -e truth/${n}f$k-1920.$s ] || ln -sf ${n}f$k-1920.n truth/${n}f$k-1920.$s; done; done
ONLYBUILD=1 nice $P run.py pics $C $f > flick.log 2>&1; ~/bin/l4-run --name "soft-copies: consecutive frames" --limit 2 --cores 2 --gb 3 --gpu -- $P run.py pics $C $f > flick.log 2>&1 || tail -5 flick.log | cut -c1-300; $P flicker.py $n $F $f; done
