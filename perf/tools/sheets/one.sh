#!/bin/bash
# one.sh TREE OUT "NAME SIZE FRAME WAY"...: WAY has or all (--light all, S samples); names from b/ of the tree
T=$PWD/$1 O=$2; shift 2; R=$(mktemp -d /tmp/3d-sheet-rt.XXXX); chmod 700 $R; export PALLADION_DAEMON=$T/palladiond PALLADION_RUNTIME_DIR=$R PALLADION_CACHE_DIR=$R/cache PALLADION_DAEMON_IDLE_EXIT=60 PLD_SHADERC=$T/pld-shaderc; mkdir -p $O
for x in "$@"; do set -- $x; w=; [ "$4" = all ] && w="--light all --light-samples ${S:-1024}"; timeout --foreground 400 tools/env $T/palladion frame $T/b/$1.pldn --preset master-1080p --size $2 --frame $3 $w --png $O/$1-$4-${2#*x}-$3.png --no-cache 2>&1 | grep -v '"frame_key"\|IDLE' | cut -c1-400; done
for p in $(pgrep -u $USER -f "^$T/palladiond"); do kill $p; done; rm -rf $R; ls -la $O
