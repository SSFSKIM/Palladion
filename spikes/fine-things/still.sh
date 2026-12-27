#!/bin/bash
# still.sh: stills of scene.py by the engine, one a line of its input: <name> VAR=value ...; run under l4-run. ENGINE: a checkout with its build
D=${ENGINE:-$HOME/fine-things/engine}; eval "$($D/tools/env --print)"; R=$D/build/release
export PLD_SAY=${PLD_SAY:-} PALLADION_DAEMON=$R/bin/palladiond PALLADION_RUNTIME_DIR=${RT:-$HOME/fine-things/run} PALLADION_CACHE_DIR=$HOME/fine-things/cache PALLADION_DAEMON_IDLE_EXIT=60 PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH
cd "$(dirname "$0")"; export PYTHONPATH=$PWD:$PYTHONPATH PALLADION_FRAME_PATH=loop
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
mkdir -p out "$PALLADION_CACHE_DIR"; mkdir -p -m700 "$PALLADION_RUNTIME_DIR"
while read -r o v; do
  [ -n "$o" ] || continue
  s=$(date +%s.%N); t=$(mktemp -d /tmp/fine-out-XXXX)
  env $v bash -c 'timeout --foreground ${LIMIT:-110} python3 ${SCRIPT:-scene.py} --at ${AT:-0} --size ${SIZE:-1920x1080} --out '$t > $t/log 2>&1 < /dev/null || grep -v "^ *$" $t/log | tail -${LINES_:-14} | cut -c1-900
  f=$(find $t -name '*.frame.png' | head -1); [ -n "$f" ] && cp "$f" out/$o.png
  echo "$o $(awk "BEGIN {print $(date +%s.%N) - $s}") s"; rm -rf $t
done
