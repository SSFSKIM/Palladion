#!/bin/bash
# films.sh TREE OUT NAME...: FR frames, ST steps of the shutter
T=$PWD/$1 O=$2; shift 2; R=$(mktemp -d /tmp/3d-sheet-rt.XXXX); chmod 700 $R; export PALLADION_DAEMON=$T/palladiond PALLADION_RUNTIME_DIR=$R PALLADION_CACHE_DIR=$R/cache PALLADION_DAEMON_IDLE_EXIT=60 PLD_SHADERC=$T/pld-shaderc
for n in "$@"; do mkdir -p $O/$n; timeout --foreground 200 tools/env $T/palladion render $T/b/$n.pldn --size ${SZ:-960x540} --shutter-steps ${ST:-8} --frames ${FR:-0-23} --no-cache --out $O/$n 2>&1 | tail -c 300; echo; ls -R $O/$n | head -5; done
for p in $(pgrep -u $USER -f "^$T/palladiond"); do kill $p; done; rm -rf $R
