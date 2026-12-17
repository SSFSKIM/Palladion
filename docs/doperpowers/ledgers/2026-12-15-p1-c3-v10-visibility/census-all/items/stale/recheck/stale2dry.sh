#!/bin/bash
# Queue item stale2-dry on palladion-cpu (M1 for V10 and V11, C3, 2026-12-17), run under queue-item.sh: the stale
# re-check (mkrider.py: admit-census.py + stale_hooks.py + stale2_hooks.py) on its synthetic scenes (stale2_dry.py)
# and, when given, V11's pinned CE case; then the same scenes under admit-census.py. The admit lines must be identical
# (ids normalised). Each stale and stale2 line is printed. Dry: no record.
#   stale2dry.sh [V11_CASE.py]
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-stale2
log() { echo "$(date -u +%FT%TZ) $*" >> stale2dry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "stale2-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkrider.py admit-census.py admit-stale2.py stale_hooks.py stale2_hooks.py >> stale2dry.log 2>&1
for F in stale2_dry.py ${1:+$1}; do
  for R in stale2 census; do
    mkdir -p $D/$R-$F/work $D/$R-$F/media && cp $F $D/$R-$F/work/
    env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
      OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
      nice -n 10 timeout 600 $PY -I -B admit-$R.py $D/$R-$F/work $D/$R-$F/media $(basename $F) $D/$R-$F.jsonl full \
      > $D/$R-$F.log 2>&1; log "dry: $F under admit-$R.py, exit $?"
  done
  python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def norm(v): return N.sub('X', json.dumps(v, sort_keys=True))
def lines(p, t): return [json.loads(l) for l in open(p) if json.loads(l).get('t') == t]
a, b = lines(sys.argv[1], 'admit'), lines(sys.argv[2], 'admit')
diff = sorted({k for x, y in zip(a, b) for k in set(x) | set(y) if norm(x.get(k)) != norm(y.get(k))})
print('dry:', sys.argv[3], 'admit lines with and without the probe:', len(a), len(b), 'identical (ids normalised):',
      len(a) == len(b) and not diff, 'differing fields:', diff)
for d in lines(sys.argv[1], 'stale'):
    print('dry:', d['scene'], 'error', d['error'], 'plays', d['plays'], 'probed', d['probed'], 'rows', d['n_rows'],
          'begin_new', d['begin_new'], 'errors', d['errors'])
    for r in d['rows'][:8]:
        print('   ', r.get('line'), r.get('anim'), r.get('subject'), r.get('on_list'), r.get('status'),
              'px', None if r.get('dist_px') is None else round(r['dist_px'], 2), 'paint', r.get('paint_differs'))
def px(r): return None if not r or r.get('px') is None else round(r['px'], 2)
for d in lines(sys.argv[1], 'stale2'):
    print('dry: stale2', d['scene'], 'error', d['error'], 'errors', d['errors'])
    for r in d['rows'][:8]:
        print('   ', r.get('line'), r.get('anim'), r.get('subject'), r.get('on_list'), 'writers',
              [w.get('kind') for w in r.get('writers') or []], 'drawn px first/last/after', px(r.get('drawn_first')),
              px(r.get('drawn_last')), px(r.get('drawn_after')), 'judged at', r.get('judged_at'), 'corrected stale',
              r.get('stale_corrected'))
" $D/stale2-$F.jsonl $D/census-$F.jsonl $F >> stale2dry.log 2>&1
done
log "stale2-dry end"
