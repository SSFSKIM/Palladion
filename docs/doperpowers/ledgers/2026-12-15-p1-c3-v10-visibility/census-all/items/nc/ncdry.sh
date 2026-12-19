#!/bin/bash
# Queue item nc-dry on palladion-cpu (M1 for V10 and V13, C3, 2026-12-17), run under queue-item.sh: the nested co-write mirror
# (mkrider.py: admit-census.py + nc_hooks.py) on its synthetic trips and controls (nc_dry.py), then the same scenes under
# admit-census.py: the admit lines must be identical (ids normalised). Each scene's recorded plays, attachment events,
# write runs by channel and reads of played members are printed. Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-nc
F=nc_dry.py
log() { echo "$(date -u +%FT%TZ) $*" >> ncdry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "nc-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkrider.py admit-census.py admit-nc.py nc_hooks.py >> ncdry.log 2>&1
for R in nc census; do
  mkdir -p $D/$R/work $D/$R/media && cp $F $D/$R/work/
  env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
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
for d in lines(sys.argv[1], 'nc'):
    print('dry:', d['scene'], 'error', d['error'], 'plays', d['plays'], 'flagged', len(d['flagged']), 'flat', d['flat_pairs'],
          'points_only', d['points_only_pairs'], 'errors', d['errors'])
    for f in d['flagged']:
        print('   play', f['play'], f['line'], 'pairs', f['n_pairs'], 'dominated', f['dominated'], f['pairs'][0])
" $D/nc.jsonl $D/census.jsonl >> ncdry.log 2>&1
log "nc-dry end"
