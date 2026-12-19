#!/bin/bash
# Queue item m1b-dry on palladion-cpu (M1 for V10 and V5, C3, 2026-12-17), run under queue-item.sh: M1b's mirror on its
# synthetic cases (m1b_dry.py) under the leaf rider (admit-m1b.py: census + m1b_hooks.py), the read rider
# (admit-m1bx.py: census + a5_hooks.py + m1b_hooks.py + m1b_reads.py) and admit-census.py alone: the admit lines must be
# identical across the three (ids normalised), and the leaf facts identical between the two riders. Each scene's
# decisions are printed (m1b_summary.py --dry). Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-m1b
F=m1b_dry.py
log() { echo "$(date -u +%FT%TZ) $*" >> m1bdry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "m1b-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkrider.py admit-census.py admit-m1b.py m1b_hooks.py >> m1bdry.log 2>&1
python3 -I mkrider.py admit-census.py admit-m1bx.py a5_hooks.py m1b_hooks.py m1b_reads.py >> m1bdry.log 2>&1
for R in m1b m1bx census; do
  mkdir -p $D/$R/work $D/$R/media && cp $F $D/$R/work/
  env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
    nice -n 10 timeout 900 $PY -I -B admit-$R.py $D/$R/work $D/$R/media $F $D/$R.jsonl full \
    > $D/$R.log 2>&1; log "dry: $F under admit-$R.py, exit $?"
done
python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def norm(v): return N.sub('X', json.dumps(v, sort_keys=True))
def lines(p, t): return [json.loads(l) for l in open(p) if json.loads(l).get('t') == t]
c = lines(sys.argv[3], 'admit')
for p in sys.argv[1:3]:
    a = lines(p, 'admit')
    diff = sorted({k for x, y in zip(a, c) for k in set(x) | set(y) if norm(x.get(k)) != norm(y.get(k))})
    print('dry: admit lines,', p.split('/')[-1], 'against admit-census.py:', len(a), len(c), 'identical (ids normalised):',
          len(a) == len(c) and not diff, 'differing fields:', diff)
l1, l2 = lines(sys.argv[1], 'm1b'), lines(sys.argv[2], 'm1b')
strip = lambda d: norm({k: v for k, v in d.items() if k not in ('sreads',)})
print('dry: leaf facts identical between the two riders:', len(l1) == len(l2) and all(strip(x) == strip(y) for x, y in zip(l1, l2)))
" $D/m1b.jsonl $D/m1bx.jsonl $D/census.jsonl >> m1bdry.log 2>&1
python3 -I m1b_summary.py --dry $D/m1bx.jsonl >> m1bdry.log 2>&1
python3 -I -c "
import json, sys
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d.get('t') != 'm1b' or d['scene'] not in ('EServedSubjects', 'ShSubjects', 'SFadeOutShiftZero', 'WNarrowLag', 'NegNoMorph'):
        continue
    for p in d['plays'][:5]:
        for lf in p['leaves']:
            print('tuple:', d['scene'], 'play', p['play'], p.get('play_kwargs'), json.dumps(lf.get('tuple'), sort_keys=True)[:400])
" $D/m1bx.jsonl >> m1bdry.log 2>&1
log "m1b-dry end"
