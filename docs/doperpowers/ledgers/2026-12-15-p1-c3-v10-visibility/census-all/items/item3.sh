#!/bin/bash
# Queue item 3 on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh (the queue lock, no live
# host hold, a one-minute load under 48). Step 0 is dry (nothing from it is a record): the fingerprint rider on
# synthetic scenes and on 3 real always_redraw scenes through the driver, the ratio rider on linalg-u1c02 S10/S13
# through the driver, the label-box row, and whether the repo's Python imports into the pinned env. Then the records:
# the T/B/U split (redraw.py over the whole set), the become-in-updater scan, the fade rows and the label-box row.
# Usage: item3.sh REV    (origin/main at the start, for the driver's start lines)
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
D=$PWD/dry-item3
log() { echo "$(date -u +%FT%TZ) $*" >> item3.log; }
run() {  # a single process of the pinned env, at nice 10, in a scratch home, with TeX on the path
  env -i HOME=$D/home TMPDIR=$D/tmp PATH=$TEX:/usr/bin:/bin LANG=en_US.UTF-8 PYTHONDONTWRITEBYTECODE=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 "$@"
}
rm -rf $D && mkdir -p $D/home $D/tmp $D/fp/work $D/fp/media
log "item 3 start, origin/main $REV, load $(cut -d' ' -f1 /proc/loadavg)"

# ---- step 0, dry
python3 -I mkfp.py admit-census.py fp_hooks.py admit-fp.py >> item3.log 2>&1
python3 -I mkratio.py admit-census.py ratio_hooks.py admit-ratio.py >> item3.log 2>&1
cp fp_dry.py $D/fp/work/
run FPS=30 nice -n 10 timeout 600 $PY -I -B admit-fp.py $D/fp/work $D/fp/media fp_dry.py $D/fp-dry.jsonl full \
  > $D/fp-dry.log 2>&1; log "dry: fingerprint, synthetic scenes, exit $?"
run nice -n 10 timeout 120 $PY -I become_diff_selftest.py $PWD > $D/become-diff-selftest.log 2>&1
log "dry: become_diff self-test, exit $?"
run nice -n 10 timeout 120 $PY -I -c "
import importlib.util, manim
s = importlib.util.spec_from_file_location('bd', '$PWD/become_diff.py'); BD = importlib.util.module_from_spec(s); s.loader.exec_module(BD)
for m in (manim.Circle(), manim.Text('ab')[0], manim.VGroup(manim.Dot())):
    d = set(vars(m))
    print(type(m).__name__, 'KEPT not in __dict__:', sorted(set(BD.KEPT) - d), '| WRITTEN not in __dict__:', sorted(set(BD.WRITTEN) - d),
          '| in __dict__, in neither:', sorted(d - set(BD.KEPT) - set(BD.WRITTEN) - {'points', 'submobjects'}))
" > $D/kept-check.log 2>&1; log "dry: KEPT/WRITTEN against live __dict__, exit $?"
mkdir -p $D/fp0/work $D/fp0/media && cp fp_dry.py $D/fp0/work/
run nice -n 10 timeout 600 $PY -I -B admit-census.py $D/fp0/work $D/fp0/media fp_dry.py $D/fp0-dry.jsonl full \
  > $D/fp0.log 2>&1; log "dry: the same scenes under admit-census.py, exit $?"
python3 -c "
import json, re, sys
N = re.compile(r'\b\d{9,}\b')
a = [N.sub('X', l) for l in open('$D/fp0-dry.jsonl') if json.loads(l)['t'] != 'fp']
b = [N.sub('X', l) for l in open('$D/fp-dry.jsonl') if json.loads(l)['t'] != 'fp']
print('dry: admit lines with and without the fingerprint hooks', len(a), len(b), 'identical (ids normalised):', a == b)
" >> item3.log 2>&1
run nice -n 10 timeout 600 $PY -I label_box.py $D/label-box-dry.jsonl > $D/label-box-dry.log 2>&1
log "dry: label box, exit $?"
run nice -n 10 timeout 120 $PY -I -c "import sys; sys.path[:0] = ['$PWD/tree/python']; import palladion, palladion.ir.container, palladion.ir.schema_fb; print('import ok', palladion.__file__)" \
  > $D/emitter.log 2>&1; log "dry: the repo's palladion (ir.container, ir.schema_fb) into the pinned env, exit $?"
python3 -c "import json; json.dump(json.load(open('ratio-pick.json'))[:2], open('$D/ratio-pick.json', 'w'))"
MODE=ratio ./start-census.sh dry-ratio.jsonl 2 $D/ratio-pick.json $REV; log "dry: ratio rider on S10/S13, done"
python3 -c "import json; p = json.load(open('fp-pick.json')); json.dump([p[i] for i in (0, 1, 2)], open('$D/fp-pick.json', 'w'))"
FPS_MAP=$PWD/fps-map.json MODE=fp ./start-census.sh dry-fp.jsonl 3 $D/fp-pick.json $REV
log "dry: fingerprint rider on 3 real scenes, done"

# ---- records
run nice -n 10 $PY -I redraw.py $B/ref redraw-scenes.json redraw-copies.json redraw-out > redraw-out.log 2>&1
log "record: T/B/U split (redraw.py), exit $?"
nice -n 10 python3 -I become_scan.py $B/ref pop/population.json census.jsonl admit_summary.py become-scan.md \
  > become-scan.log 2>&1; log "record: become-in-updater scan, exit $?"
run nice -n 10 timeout 900 $PY -I fade_redraw.py fade-rows.jsonl > fade-rows.log 2>&1
log "record: fade rows, exit $?"
run nice -n 10 timeout 900 $PY -I label_box.py label-box.jsonl > label-box.log 2>&1
log "record: label box, exit $?"
log "item 3 done, load $(cut -d' ' -f1 /proc/loadavg)"
