#!/usr/bin/env bash
# fg.sh TREE NAME -- CMD...: runs CMD in the foreground (nice 10) under TREE/tools/env with the harness env,
# only below a one-minute load of 48 and 40 GB free; writes $O/run/NAME.{start,done} (time, load).
set -euo pipefail
O="$HOME/c1/c3-v10-o12"; T="$1"; name="$2"; shift 2; [ "$1" = "--" ] && shift
load=$(cut -d' ' -f1 /proc/loadavg)
awk -v l="$load" 'BEGIN{exit !(l < 48)}' || { echo "load $load: $name not started"; exit 3; }
free=$(df -BG --output=avail "$HOME" | tail -1 | tr -dc 0-9); [ "$free" -ge 40 ] || { echo "free ${free}G: not started"; exit 4; }
mkdir -p "$O/run" "$O/rt/$name"; chmod 700 "$O/rt" "$O/rt/$name"
export PALLADION_RUNTIME_DIR="$O/rt/$name" ADMIT_ROOT="$T" PALLADION_PLD_IR="$HOME/c1/v10-admit/build/release/cpp/ir/pld-ir"
export PALLADION_DAEMON="$HOME/c1/v10-admit/build/release/bin/palladiond" PALLADION_DAEMON_IDLE_EXIT=120 PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
cd "$T"
{ date -u +%FT%TZ; echo "load $load"; } > "$O/run/$name.start"
set +e; nice -n 10 tools/env "$@"; rc=$?; set -e
{ date -u +%FT%TZ; echo "rc $rc load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/$name.done"
exit $rc
