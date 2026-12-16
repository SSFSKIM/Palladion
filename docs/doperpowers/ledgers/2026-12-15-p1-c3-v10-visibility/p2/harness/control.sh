#!/usr/bin/env bash
# Calibration: 30 oracle cases that build at the head, measured with no switch, against the release.
W="$HOME/c1/c3-v10-admit"; C="$HOME/c1/v10-admit"; H="$W/harness"; mkdir -p "$W/control"
cat "$W"/census/oracle.*.jsonl | python3 -c "
import json,sys
r=[json.loads(l) for l in sys.stdin]
b=sorted([x['case'] for x in r if x['outcome']=='builds' and x['case'].startswith('v1-')], key=lambda c:int(c[3:]))[:30]
open('$W/control/picks.txt','w').write(''.join(c+'\n' for c in b))
with open('$W/control/jobs.jsonl','w') as f:
  for c in b: f.write(json.dumps({'pop':'oracle','case':c,'family':'control','sites':[],'qualnames':{},'release':'$W/control/release/'+c+'.json'})+'\n')
"
cd "$C" && ADMIT_ROOT="$C" python3 "$H/oracle_cases.py" "$W/control/picks.txt" "$W/control/cases.jsonl"
cd "$W/control" && env -i HOME="$HOME" PATH=/usr/bin:/bin PYTHONHASHSEED=0 ORACLE_DIR="$C/tests/parity/oracle" \
  "$HOME/c1/c3-v10-suspension/env/bin/python" -I "$H/release_geo.py" --cases "$W/control/cases.jsonl" --out "$W/control/release.jsonl" --workers 4
python3 "$H/split_release.py" "$W/control/release.jsonl" "$W/control/release"
cd "$C" && python3 "$H/admit.py" "$W/control/jobs.jsonl" "$W/control/out.jsonl"
date -u +%FT%TZ > "$W/control/control.done"
