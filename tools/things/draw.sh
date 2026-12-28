#!/bin/bash
# draw.sh <script> <out.jpg> [seconds]: one still of a scene by the engine, on the L4; run under l4-run. ENGINE: a checkout with its build
D=${ENGINE:-$HOME/c1/things-52b}; eval "$($D/tools/env --print)"; R=$D/build/release
export PALLADION_DAEMON=$R/bin/palladiond PALLADION_RUNTIME_DIR=/tmp/things-rt PALLADION_CACHE_DIR=$HOME/things/cache PALLADION_DAEMON_IDLE_EXIT=60 PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH
export PYTHONPATH=$(cd "$(dirname "$1")" && pwd):$PYTHONPATH
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}  # a compiler built on another machine looks for it under that one's home
mkdir -p -m700 $PALLADION_RUNTIME_DIR; s=$(date +%s.%N); t=$(mktemp -d /tmp/things-out-XXXX)
python3 "$1" --at ${3:-0} --size ${SIZE:-1920x1080} ${LIGHT:+--light $LIGHT} --out $t > $t/log 2>&1 || tail -${LINES_:-12} $t/log
f=$(find $t -name '*.frame.png' | head -1); [ -n "$f" ] && $D/tools/env ffmpeg -v error -y -i "$f" -q:v 2 "$2" || cat $t/log | tail -20
rm -rf $t; echo "$2 $(awk "BEGIN {print $(date +%s.%N) - $s}") s"
