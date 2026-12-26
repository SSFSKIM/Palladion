#!/bin/bash
# round.sh name... : the sides of each thing into ~/things/round/<name>/<k>.png, 1024 square; under l4-run
D=$HOME/c1/things-rows; eval "$($D/tools/env --print)"; R=$D/build/release
export PALLADION_DAEMON=$R/bin/palladiond PALLADION_RUNTIME_DIR=/tmp/things-rt PALLADION_CACHE_DIR=$HOME/things/cache PALLADION_DAEMON_IDLE_EXIT=60 PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH PYTHONPATH=$HOME/things/tools:$PYTHONPATH
mkdir -p -m700 $PALLADION_RUNTIME_DIR; cd ~/things
for n in "$@"; do export THING=glb/$n.glb; t=$(mktemp -d /tmp/things-out-XXXX); python3 tools/round.py --render --size 1024x1024 --no-cache --out $t > $t/log 2>&1 || tail -8 $t/log
mkdir -p round/$n; find $t | head -20 | tail -12; k=0; for f in $(find $t -name '*.rgba' | sort); do ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s 1024x1024 -i $f -frames:v 1 -update 1 round/$n/$k.png; k=$((k+1)); done; echo $n $k; rm -rf $t; done
