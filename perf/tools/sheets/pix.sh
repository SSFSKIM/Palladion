#!/bin/bash
# pix.sh TREE OUT "NAME SIZE FRAME"...
T=$PWD/$1 O=$2; shift 2; R=$(mktemp -d /tmp/3d-sheet-rt.XXXX); chmod 700 $R; export PALLADION_DAEMON=$T/palladiond PALLADION_RUNTIME_DIR=$R PALLADION_CACHE_DIR=$R/cache PALLADION_DAEMON_IDLE_EXIT=60 PLD_SHADERC=$T/pld-shaderc; mkdir -p $O
for x in "$@"; do set -- $x; a=$(date +%s%N); timeout --foreground 120 tools/env $T/palladion frame $T/b/$1.pldn --preset ${PRESET:-master-1080p} --size $2 --frame $3 --png $O/$1-${2#*x}-$3.png --no-cache 2>&1 | grep -v '"frame_key"\|IDLE' | cut -c1-300; echo "$1 $2 $(( ($(date +%s%N)-a)/1000000 )) ms"; done
for p in $(pgrep -u $USER -f "^$T/palladiond"); do kill $p; done; rm -rf $R; (cd $O; md5sum *.png > md5.txt)
