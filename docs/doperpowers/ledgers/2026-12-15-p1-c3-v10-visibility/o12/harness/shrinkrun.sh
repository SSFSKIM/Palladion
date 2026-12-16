#!/usr/bin/env bash
# shrinkrun.sh NAME CASES.jsonl: the cases' release record (pinned Manim) and detail.py at the main tree, under $O/shrink/NAME.
set -u
O="$HOME/c1/c3-v10-o12"; N="$1"; CS="$2"; D="$O/shrink/$N"; mkdir -p "$D"
load=$(cut -d' ' -f1 /proc/loadavg); awk -v l="$load" 'BEGIN{exit !(l < 48)}' || { echo "load $load: not started"; exit 3; }
[ "$(date -u +%H%M)" \> "1428" ] && { echo "after the booking cutoff"; exit 9; }
{ date -u +%FT%TZ; echo "load $load"; } > "$O/run/shrink-$N.start"
cp "$CS" "$D/cases.jsonl"
(cd "$D" && nice -n 10 env -i HOME="$HOME" PATH="$HOME/c1/c3-v10-suspension/.TinyTeX/bin/x86_64-linux:/usr/bin:/bin" \
  PYTHONHASHSEED=0 ADMIT_NO_WATCH=1 ORACLE_DIR="$HOME/c1/v10-admit/tests/parity/oracle" \
  "$HOME/c1/c3-v10-suspension/env/bin/python" -I "$O/harness/release_geo.py" --cases "$D/cases.jsonl" --out "$D/release.jsonl" --workers 4 | tail -1)
rm -rf "$D/release"; python3 "$O/harness/split_release.py" "$D/release.jsonl" "$D/release"
"$O/fg.sh" "$HOME/c1/v10-admit" "shrink-$N-sdk" -- bash -c "for c in \$(python3 -c \"import json;[print(json.loads(l)['id']) for l in open('$D/cases.jsonl')]\"); do python3 $O/harness/detail.py \$c $D/release/\$c.json $D/cases.jsonl > $D/\$c.txt 2>&1; done"
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/shrink-$N.done"
