#!/bin/bash
# Queue item morph-dry on palladion-cpu (M1 for V10, C3, 2026-12-17), run under queue-item.sh: the morph branch's mirror
# rider (mkmorph.py: admit-census.py + ratio_hooks.py + morph_hooks.py) on V5's spec scenes (morph_dry.py), then the
# same scenes under admit-ratio.py and admit-census.py: the admit lines must match all three ways and the ratio lines
# the two ways that have them (ids normalised), so the morph hooks perturb neither record. Each morph line is printed.
# Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-morph
log() { echo "$(date -u +%FT%TZ) $*" >> morphdry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "morph-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkmorph.py admit-census.py ratio_hooks.py morph_hooks.py admit-morph.py >> morphdry.log 2>&1
python3 -I mkratio.py admit-census.py ratio_hooks.py admit-ratio.py >> morphdry.log 2>&1
for R in morph ratio census; do
  mkdir -p $D/$R/work $D/$R/media && cp morph_dry.py $D/$R/work/
  env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
    nice -n 10 timeout 600 $PY -I -B admit-$R.py $D/$R/work $D/$R/media morph_dry.py $D/$R.jsonl full \
    > $D/$R.log 2>&1; log "dry: morph_dry.py under admit-$R.py, exit $?"
done
python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def norm(v): return N.sub('X', json.dumps(v, sort_keys=True))
def lines(p, t): return [json.loads(l) for l in open(p) if json.loads(l).get('t') == t]
D = sys.argv[1]
for t, runs in (('admit', ('morph', 'ratio', 'census')), ('ratio', ('morph', 'ratio'))):
    got = [lines(f'{D}/{r}.jsonl', t) for r in runs]
    base = got[-1]
    for r, g in zip(runs, got):
        diff = sorted({k for x, y in zip(g, base) for k in set(x) | set(y) if norm(x.get(k)) != norm(y.get(k))})
        print(f'dry: {t} lines under {r} vs {runs[-1]}: {len(g)} vs {len(base)}, identical (ids normalised):',
              len(g) == len(base) and not diff, 'differing fields:', diff)
d = {}
for d in lines(f'{D}/morph.jsonl', 'morph'):
    print('dry:', d['scene'], 'error', d['error'], 'morphs', d['morphs'], 'gated', d['gated_morphs'], d['gated_pairs'],
          'counts', d['counts'], 'split', d['split'], 'rates', d['rates'], 'frozen', d['frozen_waits'], d['frozen_upd_waits'], d['frozen_upd_mobs'], 'errors', d['errors'])
    for pid, fs in d['fires'].items():
        for f in fs[:2]:
            print('   ', pid, f['line'], f['class'], f['rate'], 'main_wrong', f['main_wrong'], f['why'])
print('missing rate names:', d.get('missing_rates'))
" $D >> morphdry.log 2>&1
log "morph-dry end"
