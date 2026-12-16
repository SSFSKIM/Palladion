#!/usr/bin/env bash
# start.sh NAME -- CMD...   Starts CMD detached (nice 10) under tools/env in the v10-admit checkout,
# only while the one-minute load is below 48 and at least 40 GB are free. Writes
# $W/run/NAME.{pid,log,start}; the command itself writes its own done-marker.
set -euo pipefail
W="$HOME/c1/c3-v10-admit"
C="$HOME/c1/v10-admit"
name="$1"; shift; [ "$1" = "--" ] && shift
load=$(cut -d' ' -f1 /proc/loadavg)
if ! awk -v l="$load" 'BEGIN{exit !(l < 48)}'; then echo "load $load: $name not started"; exit 3; fi
free=$(df -BG --output=avail "$HOME" | tail -1 | tr -dc 0-9)
if [ "$free" -lt 40 ]; then echo "free ${free}G under the 40 GB floor: $name not started"; exit 4; fi
mkdir -p "$W/run"; running=$( (ls "$W"/run/*.pid 2>/dev/null || true) | while read -r p; do { kill -0 "$(cat "$p")" 2>/dev/null && echo x; } || true; done | wc -l)
if [ "$running" -ge ${ADMIT_MAX_JOBS:-13} ]; then echo "$running jobs running: $name not started"; exit 5; fi
mkdir -p "$W/run" "$W/rt"; chmod 700 "$W/rt"
export PALLADION_RUNTIME_DIR="$W/rt" ADMIT_ROOT="$C" PALLADION_PLD_IR="$C/build/release/cpp/ir/pld-ir"
export PALLADION_DAEMON="$C/build/release/bin/palladiond" PALLADION_DAEMON_IDLE_EXIT=900 PYTHONHASHSEED=0
cd "$C"
date -u +%FT%TZ > "$W/run/$name.start"; echo "load $load" >> "$W/run/$name.start"
setsid nohup nice -n 10 tools/env "$@" > "$W/run/$name.log" 2>&1 < /dev/null &
echo $! > "$W/run/$name.pid"
echo "started $name pid $(cat "$W/run/$name.pid") at load $load"
