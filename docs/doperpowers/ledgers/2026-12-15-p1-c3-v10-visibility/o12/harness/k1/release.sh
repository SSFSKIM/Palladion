#!/usr/bin/env bash
# release.sh NAME DIR: DIR/cases.jsonl recorded under the pinned Manim (P2's release_geo.py, no watched updater),
# split into DIR/release/<id>.json; below a one-minute load of 48 and before 16:28Z; run/rel-NAME.{start,done}.
set -u
K="$HOME/c1/c3-v10-k1"; N="$1"; D="$2"
[ "$(date -u +%H%M)" \< "1628" ] || { echo "after 16:28Z"; exit 9; }
load=$(cut -d' ' -f1 /proc/loadavg); awk -v l="$load" 'BEGIN{exit !(l < 48)}' || { echo "load $load: not started"; exit 3; }
mkdir -p "$K/run"; { date -u +%FT%TZ; echo "load $load pid $$"; } > "$K/run/rel-$N.start"
(cd "$D" && nice -n 10 env -i HOME="$HOME" PATH="$HOME/c1/c3-v10-suspension/.TinyTeX/bin/x86_64-linux:/usr/bin:/bin" \
  PYTHONHASHSEED=0 ADMIT_NO_WATCH=1 ORACLE_DIR="$HOME/c1/v10-admit/tests/parity/oracle" \
  "$HOME/c1/c3-v10-suspension/env/bin/python" -I "$K/harness/release_geo.py" --cases "$D/cases.jsonl" --out "$D/release.jsonl" --workers 2 | tail -1)
rc=$?
rm -rf "$D/release"; python3 "$K/harness/split_release.py" "$D/release.jsonl" "$D/release"
{ date -u +%FT%TZ; echo "rc $rc load $(cut -d' ' -f1 /proc/loadavg)"; } > "$K/run/rel-$N.done"
