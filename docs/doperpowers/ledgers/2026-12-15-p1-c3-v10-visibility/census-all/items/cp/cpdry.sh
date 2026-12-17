#!/bin/bash
# Queue item cp-dry on palladion-cpu (M1 for V10 and V5, C3, 2026-12-17), run under queue-item.sh: the copies facts
# (mkrider.py: admit-census.py + cp_hooks.py) on its synthetic trips and controls (cp_dry.py), then the same scenes under
# admit-census.py: the admit lines must be identical (ids normalised). Each scene's recorded plays, attachment events,
# per-play facts, resumes and stops are printed. Dry: no record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-cp
F=cp_dry.py
log() { echo "$(date -u +%FT%TZ) $*" >> cpdry.log; }
rm -rf $D && mkdir -p $D/home $D/tmp
log "cp-dry start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkrider.py admit-census.py admit-cp.py cp_hooks.py >> cpdry.log 2>&1
for R in cp census; do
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
for d in lines(sys.argv[1], 'copies'):
    print('dry:', d['scene'], 'error', d['error'], 'plays', d['plays'], 'with carrier', d['plays_with_carrier'],
          'counts', d['counts'], 'apart', d['apart'], 'probes', d['probes'], 'errors', d['errors'])
    for pid, fs in d['fires'].items():
        for f in fs[:2]:
            print('   ', pid, f.get('line'), f.get('cls'), f.get('mob'), 'main_wrong', f.get('main_wrong'), f.get('channels'))
    for p in d['play_facts'][:4]:
        print('   play', p['play'], p['line'], 'frames', p['frames'], 'all frames', p.get('all_frames'), 'first', p.get('first_frame'), 'first stripped', p.get('first_frame_stripped'))
        for x in p['leaves']:
            print('     ', x['class'], '->', x['manim_class'], x.get('defined_in'), 'args', [(g['param'], g['value'], g['channels']) for g in x.get('args', [])], 'overlap', x.get('arg_carrier_overlap'), 'rate', x['rate'], 'default', x['rate_is_default'], 'rev', x['reverse'],
                  'groups', [(g['class'], g['rate'], g['rate_is_default'], g['reverse']) for g in x['groups']],
                  'carriers', [(c['cls'], c['kinds'], c['suspended'], c['in'], c.get('writes')) for c in x['carriers']])
    for r in d['resumes'][:4]:
        print('   resume', r['play'], r['mob'], r['kinds'], 'channels', r['channels'], 'follows', r['follows'], 'constant', r['constant'], 'stays', r.get('stays'), 'author', r['author'])
    for s in d['stops'][:4]:
        print('   stop', s['how'], s['line'], s['cls'], s['kinds'], 'drawn', s['drawn'], 'moved', s['moved'], 'follows', s['follows'], 'w_old', s['w_old'], 'w_new', s['w_new'], 'later', s['later'], 'checks', len(s['checks']))
" $D/cp.jsonl $D/census.jsonl >> cpdry.log 2>&1
log "cp-dry end"
