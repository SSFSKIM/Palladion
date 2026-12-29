#!/bin/bash
# rows.sh (PARSE=$(base64 < parse.py)): in a job alone on a card. sc-out: the head's timing build, sc-base: what it stands on; pk: scenes with copies, pk2: films without.
export PALLADION_REQUIRE_GPU=1 PALLADION_DAEMON_IDLE_EXIT=8 PALLADION_GPU_SHARE_MEMORY=0
W=$(mktemp -d /tmp/sc-w.XXXX); export PALLADION_CACHE_DIR=$W/p __GL_SHADER_DISK_CACHE_PATH=$W/gl; mkdir -p $W/p $W/gl; chmod +x sc-out/pal* sc-base/pal*
echo "$PARSE" | base64 -d > $W/parse.py
nvidia-smi --query-gpu=name,clocks.sm,power.draw,utilization.gpu --format=csv,noheader; nvidia-smi --query-compute-apps=pid,used_memory --format=csv,noheader; cat /proc/loadavg
run() { timeout 280 tools/env $1/palladion master $2 --preset master-1080p --size $3 $4 --out $R/o.mp4 --no-cache --json > $R/out 2>&1; sed -n 's/.*"job_seconds": \([0-9.]*\).*/\1/p' $R/out | head -1; }
open() { R=$(mktemp -d /tmp/sc-rt.XXXX); chmod 700 $R; export PALLADION_RUNTIME_DIR=$R; }
shut() { nvidia-smi --query-gpu=clocks.sm,power.draw,memory.used --format=csv,noheader; sleep 10; rm -rf $R; }
echo "#### pipelines with nothing kept"; open; export PLD_PIPES=1; t=$SECONDS
for k in 1 2 3; do run sc-out "pk/k1-20/*.pldn" 1920x1080 "--shutter-angle 180"; done; run sc-out "pk/s1-20/*.pldn" 1920x1080 "--shutter-angle 180"; sleep 6
echo "$((SECONDS - t)) s"; cat $R/*.log > $W/pipes.txt; unset PLD_PIPES; grep -c PIPE $W/pipes.txt; grep PIPE $W/pipes.txt | grep -i "crowd\|glow\|finish\|shutter\|lookup" | sort -k2 -n -r | head -70; echo "the longest of all:"; grep PIPE $W/pipes.txt | sort -k2 -n -r | head -12; shut
row() {  # scene size form
  open; H="--shutter-angle 180"; [ $3 = eight ] && H="--shutter-steps 8"; unset PLD_PASSES; [ $3 = passes ] && export PLD_PASSES=1
  t=$SECONDS k=0 all=""; while [ $k -lt 5 ] || [ $((SECONDS - t)) -lt 16 ]; do n=$(cat $R/*.log 2>/dev/null | wc -l); all="$all $(run sc-out "pk/$1/*.pldn" $2 "$H")"; k=$((k+1)); [ $((SECONDS - t)) -gt 110 ] && break; done
  echo "== $1 $2 $3, seconds for 24 frames:$all"; grep -iE 'error|refused|message' $R/out | head -3 | cut -c1-300
  [ $3 = passes ] && { cat $R/*.log | tail -n +$((n + 1)) > $R/part.txt; python3 -I $W/parse.py $R/part.txt 16; }; unset PLD_PASSES; shut; }
for a in "k1-23 1920x1080 one" "s1-23 1920x1080 one" "k400-23 1920x1080 one" "k1-23 3840x2160 passes" "k1-23 3840x2160 one" "k1-23 3840x2160 eight" "s1-23 3840x2160 passes" "s1-23 3840x2160 one" "s1-23 3840x2160 eight"; do row $a; done
echo "#### films without copies: whole, seconds, what it stands on and the head in turn"
for f in pk2/*; do for w in sc-base sc-out sc-base sc-out; do open; all=""; for k in 1 2 3 4; do all="$all $(run $w "$f/*.pldn" 1920x1080 "--shutter-angle 180")"; done; echo "== $(basename $f) $w:$all"; grep -iE 'error|refused|message' $R/out | head -2 | cut -c1-300; sleep 9; rm -rf $R; [ $((SECONDS)) -gt ${MOST:-2900} ] && break 2; done; done
nvidia-smi --query-gpu=name,clocks.sm,power.draw --format=csv,noheader; rm -rf $W
