#!/bin/bash
# batches.sh: on palladion-l4, under the measuring lock: rows of the batches from the front, then the same forms' pictures compared with one another
cd "$(dirname "$0")"; P=$(cat py); F=b-k4-g1-core,b-k4-g1-core-n1,b-k4-g1-core-n2,b-k4-g1-core-n4,b-k4-g1-core-n8; C=grass-1920,leaves-1920,bay-1920,snow-1920,cells-1920; ONLYBUILD=1 nice $P run.py times $C $F
flock -w 20000 ~/locks/measure sh -c "MS=500 timeout 400 $P run.py times $C $F; timeout 100 $P run.py pics $C $F > /dev/null" 2>&1 | grep " ms " | sed -E 's/nearfar.*widery [0-9.]+//'; for n in ${C//,/ }; do $P same.py $n ${F//,/ }; done; rm -f out/*
