#!/bin/bash
# Queue item "rr" on palladion-cpu (M1 for V10 and V3, C3, 2026-12-17), run whole under queue-item.sh and the rows lock
# (~/c1/c3-rows.lock, as other lanes' CE rows take it): the restoring-remover-in-a-group recorder (admit-rr.py:
# admit-census.py + rr_hooks.py, each unit at its own fps from fps793-map.json) over V3's four scenes, the kept file of
# each (rr-pick.json, from ratio-pick.json), width 4 under the guards; then its admit lines against the own-fps rerun's
# (RFPS, ids normalised) and the summary (rr_summary.py). Measured (census mirror), own fps.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
RFPS=$2
export WIDTH_GUARD=1
python3 -I mkriderfps.py admit-census.py admit-rr.py rr_hooks.py >> item-rr.log 2>&1
python3 -I -c "
import json
want = ['c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S10_OrderBook.py|S10_OrderBook',
        'c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1|S19_LiveTrading.py|S19_LiveTrading',
        'calcab-u8c02-integrals-in-context|scenes.py|S03_UnitsOfArea',
        'c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1|S08_OrderBook.py|S08_OrderBook']
pick = [e for e in json.load(open('ratio-pick.json')) if '|'.join((e[0], e[1], e[2][0])) in want]
assert len(pick) == 4, pick
json.dump(pick, open('rr-pick.json', 'w'))
print('rr pick', len(pick))" >> item-rr.log 2>&1
echo "$(date -u +%FT%TZ) rr start, origin/main $REV, pick $(sha256sum rr-pick.json | cut -c1-16), fps map" \
  "$(sha256sum fps793-map.json | cut -c1-16)" >> item-rr.log
FPS_MAP=$PWD/fps793-map.json MODE=rr ./start-census.sh rr.jsonl 4 rr-pick.json $REV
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
a = adm('rr.jsonl')
b = adm(sys.argv[1], set(a))
diff = sorted(k for k in a if a[k] != b.get(k))
print('admit lines, rr against the own-fps rerun (ids normalised):', len(a), len(b), 'differ:', len(diff), diff)" \
  "$RFPS" >> item-rr.log 2>&1
nice -n 10 python3 -I rr_summary.py rr.jsonl lists/s605.jsonl lists/s589.jsonl rr-summary.md > /dev/null 2>> item-rr.log
echo "$(date -u +%FT%TZ) rr done" >> item-rr.log
