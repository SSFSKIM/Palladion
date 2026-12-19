#!/bin/bash
# Queue item rr-dry on palladion-cpu (M1 for V10 and V3, C3, 2026-12-17), run under queue-item.sh: the
# restoring-remover-in-a-group recorder (mkriderfps.py: admit-census.py + rr_hooks.py, FPS 30 here) on its synthetic
# scenes (rr_dry.py), then the same scenes under admit-census.py: the admit lines must be identical (ids normalised).
# Each scene's records are printed through rr_summary.py --dry. Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-rr
F=rr_dry.py
log() { echo "$(date -u +%FT%TZ) $*" >> rrdry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "rr-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkriderfps.py admit-census.py admit-rr.py rr_hooks.py >> rrdry.log 2>&1
for R in rr census; do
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
" $D/rr.jsonl $D/census.jsonl >> rrdry.log 2>&1
python3 -I -c "
import json, sys
units = 0
with open(sys.argv[2], 'w') as o:
    for l in open(sys.argv[1]):
        d = json.loads(l)
        if d.get('t') == 'rr':
            o.write(l)
            o.write(json.dumps({'t': 'unit', 'video': 'dry', 'unit': 'rr_dry.py', 'only': [d['scene']]}) + '\n')
" $D/rr.jsonl $D/rr-units.jsonl >> rrdry.log 2>&1
python3 -I rr_summary.py --dry $D/rr-units.jsonl >> rrdry.log 2>&1
log "rr-dry end"
