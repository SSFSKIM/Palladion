#!/bin/bash
# Queue item po-dry on palladion-cpu (M1 for V10 and V3, C3, 2026-12-17), run under queue-item.sh: the paint-order
# recorder (mkriderfps.py: admit-census.py + po_hooks.py, FPS 30 here) on its synthetic scenes (po_dry.py), then the
# same scenes under admit-census.py: the admit lines must be identical (ids normalised). Each scene's records are
# printed through po_summary.py --dry. Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-po
F=po_dry.py
log() { echo "$(date -u +%FT%TZ) $*" >> podry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "po-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkriderfps.py admit-census.py admit-po.py po_hooks.py >> podry.log 2>&1
for R in po census; do
  mkdir -p $D/$R/work $D/$R/media && cp $F $D/$R/work/
  env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 FPS=30 \
    nice -n 10 timeout 600 $PY -I -B admit-$R.py $D/$R/work $D/$R/media $F $D/$R.jsonl full \
    > $D/$R.log 2>&1; log "dry: $F under admit-$R.py, exit $?"
done
python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def norm(v): return N.sub('X', json.dumps(v, sort_keys=True))
def lines(p, t): return [json.loads(l) for l in open(p) if json.loads(l).get('t') == t]
a, b = lines(sys.argv[1], 'admit'), lines(sys.argv[2], 'admit')
diff = sorted({k for x, y in zip(a, b) for k in set(x) | set(y) if norm(x.get(k)) != norm(y.get(k))})
print('dry: admit lines with and without the recorder:', len(a), len(b), 'identical (ids normalised):',
      len(a) == len(b) and not diff, 'differing fields:', diff)
" $D/po.jsonl $D/census.jsonl >> podry.log 2>&1
python3 -I -c "
import json, sys
with open(sys.argv[2], 'w') as o:
    for l in open(sys.argv[1]):
        d = json.loads(l)
        if d.get('t') == 'po':
            o.write(l)
            o.write(json.dumps({'t': 'unit', 'video': 'dry', 'unit': 'po_dry.py', 'only': [d['scene']]}) + '\n')
" $D/po.jsonl $D/po-units.jsonl >> podry.log 2>&1
python3 -I po_summary.py --dry $D/po-units.jsonl >> podry.log 2>&1
log "po-dry end"
