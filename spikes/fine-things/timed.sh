#!/bin/bash
# timed.sh: what each node of a frame costs, for scene.py's packages; a line of its input: <name> VAR=value ... Run on a card alone or say so.
# HEIGHTS: "1080 540 270": the picture's height, so how far away the thing seems
D=${ENGINE:-$HOME/fine-things/engine}; eval "$($D/tools/env --print)"; R=$D/build/release; H=$HOME/fine-things
cd "$(dirname "$0")"; export PYTHONPATH=$PWD:$PYTHONPATH PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH PALLADION_RUNTIME_DIR=$H/run PALLADION_DAEMON_IDLE_EXIT=20 PALLADION_CACHE_DIR=$H/cache PLD_RAYS=1
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
while read -r o v; do
  [ -n "$o" ] || continue
  p=$H/packages/$o; [ -s $p/scene.pldn ] || { mkdir -p $p; env FPS=30 SECONDS=2 $v python3 ${SCRIPT:-scene.py} --build --out $p > $p/log 2>&1 || tail -5 $p/log; }
  for h in ${HEIGHTS:-1080}; do
    t=$(mktemp -d /tmp/fine-timed-XXXX)
    timeout ${LIMIT:-280} $R/cpp/render/source/pld-first-3d $p/scene.pldn $t/out 30 ${COUNT:-24} $((h * 16 / 9)) $h 8 ${MODE:-passes} surface-given2 4 3 4 1 > $t/log 2>&1 || tail -5 $t/log | cut -c1-600
    python3 timed.py "$o $h" $t; rm -rf $t
  done
done
