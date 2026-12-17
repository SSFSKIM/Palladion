#!/bin/bash
# Queue item 5-dry on palladion-cpu (M1 for V10, C3, 2026-12-17), run under queue-item.sh before item 5: the ratio
# rider rebuilt with P1's author frame (`_scene_code`: the work tree less the repair layer, scene_checks.py) and the lag
# record by V5's lag PR's raw fields; the synthetic ratio scenes (ratio_dry.py, LagGlyph and LagForms among them) under
# it, then the driver on linalg-u1c02 S10/S13 (ratio-pick.json's first two); every fire's and lag site's line and fields
# printed. Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-item5
rm -rf $D dry5-ratio.jsonl dry5-ratio.jsonl.* scratch-dry5-ratio.jsonl && mkdir -p $D/home $D/tmp $D/syn/work $D/syn/media
log() { echo "$(date -u +%FT%TZ) $*" >> item5dry.log; }
log "item 5-dry start, origin/main $REV, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkratio.py admit-census.py ratio_hooks.py admit-ratio.py >> item5dry.log 2>&1
cp ratio_dry.py $D/syn/work/
env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
  OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
  nice -n 10 timeout 900 $PY -I -B admit-ratio.py $D/syn/work $D/syn/media ratio_dry.py $D/syn.jsonl full \
  > $D/syn.log 2>&1; log "dry: synthetic ratio scenes, exit $?"
python3 -I -c "import json; json.dump(json.load(open('ratio-pick.json'))[:2], open('$D/ratio-pick.json', 'w'))"
MODE=ratio ./start-census.sh dry5-ratio.jsonl 2 $D/ratio-pick.json $REV
python3 -I -c "
import ast, json, sys
fn = next(n for n in ast.parse(open('ratio_summary.py').read()).body if getattr(n, 'name', None) == 'lag_refused')
ns = {}
exec(compile(ast.Module([fn], []), 'ratio_summary.py', 'exec'), ns)
for p in sys.argv[1:]:
    for l in open(p):
        d = json.loads(l)
        if d.get('t') != 'ratio':
            continue
        lines = sorted({(k, f['line']) for k, v in d.get('fires', {}).items() for f in v})
        print('dry:', d['scene'], 'error', d.get('error'), 'counts', d.get('counts'), 'fire lines', lines,
              'n_lag_glyph', d.get('n_lag_glyph'), 'errors', d.get('errors'))
        for g in d.get('lag_glyph', [])[:12]:
            why = ns['lag_refused'](g)
            print('  lag site:', {k: g.get(k) for k in ('line', 'form', 'family', 'subject', 'kind', 'declares',
                                                        'lag_ratio', 'typesets', 'part_inked', 'other_drawn', 'plays')},
                  'REFUSED: ' + why if why else 'admitted')
" $D/syn.jsonl dry5-ratio.jsonl >> item5dry.log 2>&1
log "item 5-dry end"
