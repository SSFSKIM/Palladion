#!/usr/bin/env bash
# fg.sh NAME -- CMD...: CMD in the foreground (nice 10) under the origin/main-identical tree's tools/env, only below a
# one-minute load of 48, 40 GB free and before 16:28Z; writes run/NAME.{start,done} (UTC time, load, rc).
set -euo pipefail
K="$HOME/c1/c3-v10-k1"; T="$HOME/c1/v10-admit"; name="$1"; shift; [ "$1" = "--" ] && shift
[ "$(date -u +%H%M)" \< "1628" ] || { echo "after 16:28Z: $name not started"; exit 9; }
load=$(cut -d' ' -f1 /proc/loadavg)
awk -v l="$load" 'BEGIN{exit !(l < 48)}' || { echo "load $load: $name not started"; exit 3; }
free=$(df -BG --output=avail "$HOME" | tail -1 | tr -dc 0-9); [ "$free" -ge 40 ] || { echo "free ${free}G: not started"; exit 4; }
mkdir -p "$K/run" "$K/rt/$name"; chmod 700 "$K/rt" "$K/rt/$name"
export PALLADION_RUNTIME_DIR="$K/rt/$name" ADMIT_ROOT="$T" PALLADION_PLD_IR="$T/build/release/cpp/ir/pld-ir"
export PALLADION_DAEMON="$T/build/release/bin/palladiond" PALLADION_DAEMON_IDLE_EXIT=120 PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
cd "$T"
{ date -u +%FT%TZ; echo "load $load pid $$"; } > "$K/run/$name.start"
set +e; nice -n 10 tools/env "$@"; rc=$?; set -e
{ date -u +%FT%TZ; echo "rc $rc load $(cut -d' ' -f1 /proc/loadavg)"; } > "$K/run/$name.done"
exit $rc
