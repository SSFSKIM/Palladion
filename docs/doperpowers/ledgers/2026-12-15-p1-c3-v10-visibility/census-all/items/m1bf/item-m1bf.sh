#!/bin/bash
# Queue item "m1bf" on palladion-cpu (M1 for V10, V5 and V13, C3, 2026-12-17), run whole under queue-item.sh: M1b's
# riders at each scene's own fps (mkriderfps.py; C3: the narrowing runs on own-fps traces). The leaf rider with play
# tuples (admit-m1bf.py: census + m1b_hooks.py) over the 793 (ratio-pick.json; FPS_MAP from fps793.jsonl), width 8; the
# read rider (admit-m1bxf.py: census + a5_hooks.py + m1b_hooks.py + m1b_reads.py) over the baked route's 5 files
# (m1b-baked-pick.json; each file's own fps from fps793.jsonl's file rows), width 2. Then: its admit lines against the
# own-fps rerun's (rfps.jsonl, ids normalised), M1b's summary at 64d96ec8a's predicate on these traces, and the
# served-entry tuples by route (m1b_tuples.py). The narrowing is matched later against V5's derived records.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkriderfps.py admit-census.py admit-m1bf.py m1b_hooks.py >> item-m1bf.log 2>&1
python3 -I mkriderfps.py admit-census.py admit-m1bxf.py a5_hooks.py m1b_hooks.py m1b_reads.py >> item-m1bf.log 2>&1
python3 -I -c "
import json
m = {}
for l in open('fps793.jsonl'):
    r = json.loads(l)
    for x in r['files']:
        m[x['file']] = x['fps'] if x['fps'] is not None else 30
json.dump(m, open('fps793-files-map.json', 'w'))
print('fps file map', len(m))" >> item-m1bf.log 2>&1
echo "$(date -u +%FT%TZ) m1bf start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16), baked pick" \
  "$(sha256sum m1b-baked-pick.json | cut -c1-16), fps maps $(sha256sum fps793-map.json | cut -c1-16)" \
  "$(sha256sum fps793-files-map.json | cut -c1-16)" >> item-m1bf.log
FPS_MAP=$PWD/fps793-map.json MODE=m1bf ./start-census.sh m1bf.jsonl 8 ratio-pick.json $REV
FPS_MAP=$PWD/fps793-files-map.json MODE=m1bxf ./start-census.sh m1bxf.jsonl 2 m1b-baked-pick.json $REV
python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def adm(p):
    out, buf = {}, []
    for l in open(p):
        if '\"t\": \"admit\"' not in l and '\"t\": \"unit\"' not in l:
            continue
        d = json.loads(l)
        if d['t'] == 'admit':
            buf = [d]
            continue
        if buf:
            out['|'.join((d['video'], d['unit'], d['only'][0]))] = N.sub('X', json.dumps(buf[0], sort_keys=True))
        buf = []
    return out
a, b = adm('m1bf.jsonl'), adm('rfps.jsonl')
diff = sorted(k for k in a if a[k] != b.get(k))
print('admit lines, m1bf against rfps (ids normalised):', len(a), len(b), 'differ:', len(diff), diff[:5])" >> item-m1bf.log 2>&1
nice -n 10 python3 -I m1b_summary.py m1bf.jsonl m1bxf.jsonl rfps-out/routes-own-fps.jsonl sum-settled-verdicts.jsonl \
  lists/s605.jsonl lists/s589.jsonl pop/population.json m1bf-summary.md m1bf-scenes.jsonl >> item-m1bf.log 2>&1
nice -n 10 python3 -I m1b_tuples.py m1bf.jsonl rfps-out/routes-own-fps.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl \
  lists/s589.jsonl tuples.jsonl tuples.md >> item-m1bf.log 2>&1
echo "$(date -u +%FT%TZ) m1bf done" >> item-m1bf.log
