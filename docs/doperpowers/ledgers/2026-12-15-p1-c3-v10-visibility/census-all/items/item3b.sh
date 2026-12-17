#!/bin/bash
# Queue item 3b on palladion-cpu (M1 for V10, C3, 2026-12-17), run under queue-item.sh: item 3's dry re-checks after
# two fixes. The fingerprint rider rebuilt with fp_hooks' quiet window (P1's current call cleared around the hook's own
# work), the synthetic scenes under it and under admit-census.py, the admit lines compared field by field (ids
# normalised); and the repo's Python import with cpp/ir/schema staged. Dry: nothing here is a record.
cd $HOME/c1/c3-v10-m1 || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-item3b
log() { echo "$(date -u +%FT%TZ) $*" >> item3b.log; }
run() {
  env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 "$@"
}
rm -rf $D && mkdir -p $D/home $D/tmp $D/fp/work $D/fp/media $D/fp0/work $D/fp0/media
log "item 3b start, load $(cut -d' ' -f1 /proc/loadavg)"
python3 -I mkfp.py admit-census.py fp_hooks.py admit-fp.py >> item3b.log 2>&1
cp fp_dry.py $D/fp/work/ && cp fp_dry.py $D/fp0/work/
run FPS=30 nice -n 10 timeout 600 $PY -I -B admit-fp.py $D/fp/work $D/fp/media fp_dry.py $D/fp-dry.jsonl full \
  > $D/fp-dry.log 2>&1; log "dry: fingerprint, synthetic scenes, exit $?"
run nice -n 10 timeout 600 $PY -I -B admit-census.py $D/fp0/work $D/fp0/media fp_dry.py $D/fp0-dry.jsonl full \
  > $D/fp0.log 2>&1; log "dry: the same scenes under admit-census.py, exit $?"
python3 -I -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
def norm(v): return N.sub('X', json.dumps(v, sort_keys=True))
a = [json.loads(l) for l in open(sys.argv[1]) if json.loads(l)['t'] != 'fp']
b = [json.loads(l) for l in open(sys.argv[2]) if json.loads(l)['t'] != 'fp']
diff = sorted({k for x, y in zip(a, b) for k in set(x) | set(y) if norm(x.get(k)) != norm(y.get(k))})
fp = sum(1 for l in open(sys.argv[2]) if json.loads(l)['t'] == 'fp')
print('dry: admit lines with and without the fingerprint hooks', len(a), len(b), 'identical (ids normalised):',
      len(a) == len(b) and not diff, 'differing top-level fields:', diff, 'fp lines:', fp)
" $D/fp0-dry.jsonl $D/fp-dry.jsonl >> item3b.log 2>&1
run nice -n 10 timeout 120 $PY -I -c "import sys; sys.path[:0] = ['$PWD/tree/python']; import palladion, palladion.ir.container, palladion.ir.schema_fb; print('import ok', palladion.__file__)" \
  > $D/emitter.log 2>&1; log "dry: the repo's palladion (ir.container, ir.schema_fb) into the pinned env, exit $?"
log "item 3b end"
