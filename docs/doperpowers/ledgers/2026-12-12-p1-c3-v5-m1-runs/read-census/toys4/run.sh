#!/usr/bin/env bash
# Runs toys4.py once on palladion-cpu, detached, under the host's start rule (one-minute load below 48), at nice 10.
# Writes toys4.jsonl, toys4.err and toys4.done (exit code and end time) beside itself.
set -u
D="$(cd "$(dirname "$0")" && pwd)"
PY=$HOME/c1/c3-v10-suspension/env/bin/python
L=$(cut -d' ' -f1 /proc/loadavg)
if awk -v l="$L" 'BEGIN{exit !(l>=48)}'; then echo "load $L: not started" > "$D/toys4.done"; exit 3; fi
echo "start $(date -u +%FT%TZ) load $L" > "$D/toys4.start"
nice -n 10 "$PY" -I "$D/toys4.py" "$D/toys4.jsonl" 2> "$D/toys4.err"
echo "exit $? $(date -u +%FT%TZ)" > "$D/toys4.done"
