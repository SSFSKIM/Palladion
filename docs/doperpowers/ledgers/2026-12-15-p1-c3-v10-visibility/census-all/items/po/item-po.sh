#!/bin/bash
# Queue item "po" on palladion-cpu (M1 for V10 and V3, C3, 2026-12-17), run whole under queue-item.sh and the rows lock:
# the paint-order recorder (admit-po.py: admit-census.py + po_hooks.py; head-independent CE facts) over the 793, the
# kept file of each (ratio-pick.json), each at its own fps (fps793-map.json), width 8 under the guards; then its admit
# lines against the own-fps rerun's (RFPS, ids normalised) and the summary (po_summary.py). Measured (census mirror).
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
RFPS=$2
export WIDTH_GUARD=1
python3 -I mkriderfps.py admit-census.py admit-po.py po_hooks.py >> item-po.log 2>&1
echo "$(date -u +%FT%TZ) po start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16), fps map" \
  "$(sha256sum fps793-map.json | cut -c1-16)" >> item-po.log
FPS_MAP=$PWD/fps793-map.json MODE=po ./start-census.sh po.jsonl 8 ratio-pick.json $REV
python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def adm(p, keep=None):
    out, buf = {}, []
    for l in open(p):
        if '\"t\": \"admit\"' not in l and '\"t\": \"unit\"' not in l:
            continue
        d = json.loads(l)
        if d['t'] == 'admit':
            buf = [d]
            continue
        k = '|'.join((d['video'], d['unit'], d['only'][0]))
        if buf and (keep is None or k in keep):
            out[k] = N.sub('X', json.dumps(buf[0], sort_keys=True))
        buf = []
    return out
a = adm('po.jsonl')
b = adm(sys.argv[1], set(a))
diff = sorted(k for k in a if a[k] != b.get(k))
print('admit lines, po against the own-fps rerun (ids normalised):', len(a), len(b), 'differ:', len(diff), diff[:20])" \
  "$RFPS" >> item-po.log 2>&1
nice -n 10 python3 -I po_summary.py po.jsonl proved/m1bf-scenes.jsonl po-summary.md po-scenes.jsonl 2>> item-po.log
echo "$(date -u +%FT%TZ) po done" >> item-po.log
