#!/bin/bash
# film.sh <out.mp4> VAR=value ...: a film of stage.py by the engine with its motion blur, 1080p; run under l4-run. SECONDS_: how long
o=$1; shift; cd "$(dirname "$0")"
D=${ENGINE:-$HOME/c1/things-52b}; eval "$($D/tools/env --print)"; R=$D/build/release
export PALLADION_DAEMON=$R/bin/palladiond PALLADION_RUNTIME_DIR=/tmp/things-rt PALLADION_CACHE_DIR=$HOME/things/cache PALLADION_DAEMON_IDLE_EXIT=60 PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH PYTHONPATH=$PWD:$PYTHONPATH
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
mkdir -p -m700 $PALLADION_RUNTIME_DIR; s=$(date +%s.%N); t=$(mktemp -d /tmp/things-film-XXXX)
env "$@" SECONDS=${LONG:-8} python3 stage.py --encode --preset master-1080p --out $t > $t/log 2>&1 || tail -12 $t/log
f=$(find $t -name '*.mp4' | head -1); [ -n "$f" ] && cp "$f" "$o" || tail -20 $t/log; ls -la $t/*.pldn 2>/dev/null | cut -c20-
rm -rf $t; echo "$o $(awk "BEGIN {print $(date +%s.%N) - $s}") s"
