#!/bin/bash
# neart.sh warm|time: what the near gather costs a film's frame (the program named in `final`, 1080p, 8 steps from two views): none and 16, 64, 256 joined rays a place; alone on an L4
cd ~/c1/c12-light-keys-out; mkdir -p rt neart pipes-near; chmod 700 rt; export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_GPU_SHARE_MEMORY=0 PALLADION_GPU_NO_VALIDATION=1 PLD_PIPES=$PWD/pipes-near PLD_THREADS=4 PLD_STEPS=8
D=$HOME/.local/share/palladion-deps/linux-x86_64; for l in $(ldd near-near8f 2>/dev/null | grep "not found" | awk "{print \$1}" | sort -u); do f=$(find $D/ -name $l 2>/dev/null | head -1); [ -n "$f" ] && export LD_LIBRARY_PATH=$(dirname $f):$LD_LIBRARY_PATH; done
P=$(cat final 2>/dev/null || echo 16); echo "program $P"
run() { f=$1 r=$2 a=$3 t=$4 lim=$5; if [ $a = none ]; then unset PLD_ARRIVED; else export PLD_ARRIVED=$a; fi; s=$(date +%s); timeout --foreground $lim ./near-$P pk/$f/scene.pldn neart/$f.$P-$a.$t $r > neart/$f.$P-$a.$t.log 2>&1; echo "$f $a $t exit $? $(( $(date +%s)-s )) s $(wc -l < neart/$f.$P-$a.$t.jsonl)"; }
S="classroom:285-304 diorama:92-111 music:122-141"
if [ $1 = warm ]; then for x in $S; do for a in none 16 64 256; do run ${x%:*} ${x#*:} $a warm 600; done; done; exit; fi
nvidia-smi --query-gpu=clocks.sm,utilization.gpu,temperature.gpu --format=csv,noheader; date -u
for x in $S; do for a in none 16 64 256; do run ${x%:*} ${x#*:} $a passes 60; done; done
export PLD_WHOLE=1; for x in $S; do for a in 256 64 16 none; do run ${x%:*} ${x#*:} $a whole 60; done; done
nvidia-smi --query-gpu=clocks.sm,utilization.gpu,temperature.gpu --format=csv,noheader; date -u
