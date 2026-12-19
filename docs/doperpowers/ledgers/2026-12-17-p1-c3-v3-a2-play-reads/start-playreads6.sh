#!/bin/bash
# Run 6 of the (a2) mirror (C3 V3, 2026-12-17): option 1 with TransformFromCopy beside others (opt1t) beside option 1
# and the cut, over the scenes run 5 found option 1 refusing a read in (pick-opt1-refused.json), on palladion-cpu. Each step takes the
# C3 rows lock for itself alone and starts only while no host hold is on (host_hold.py, a copy of
# tools/lib/host_hold.py) and the one-minute load is below 48: the planted validation (stopping on any
# misclassified), the proved list's CE record (play_ends_manim.py), then the driver at width 1, which takes the lock
# per unit (ROWSLOCK, HOLDCHECK), then score.py. Nice 10, the pinned env; run.log has each step's line.
cd $HOME/c1/c3-v3-a2tfc || exit 1
B=$HOME/c1/c3-v10-suspension
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
L=$HOME/c1/c3-rows.lock
export PALLADION_RUNTIME_DIR=$(mktemp -d $PWD/rt.XXXX)
chmod 700 $PALLADION_RUNTIME_DIR
take() {
  while :; do
    exec 9>>"$L"; flock 9
    l=$(cut -d" " -f1 /proc/loadavg)
    if /usr/bin/python3 host_hold.py check palladion-cpu 2>/dev/null && awk -v l=$l 'BEGIN{exit !(l<48)}'; then
      echo "$1 at load $l $(date -u +%FT%TZ)" >> run.log; return
    fi
    exec 9>&-; sleep 30
  done
}
give() { exec 9>&-; }
take planted
mkdir -p planted-media
PATH=$TEX:/usr/bin:/bin nice -n 10 $PY -I -B playreads.py $PWD planted-media x planted.jsonl planted >> run.log 2>&1
echo "planted rc=$? $(date -u +%FT%TZ)" >> run.log
give
python3 -c '
import json, sys
rows = [json.loads(l) for l in open("planted.jsonl")]
bad = [r["scene"] for r in rows if r["want"] != r["got"]]
owner = [r for r in rows if r["scene"] == "PlantedOwnerAfter"]
answers = owner[0]["opt1_answers"] if owner else []
if not answers or any(e.get("wrong") is not False for e in answers):
    bad.append("PlantedOwnerAfter answers")
print("planted", len(rows), "bad", bad)
sys.exit(1 if bad or len(rows) != 14 else 0)' >> run.log 2>&1 || { echo "planted failed: stop $(date -u +%FT%TZ)" >> run.log; rm -rf $PALLADION_RUNTIME_DIR; exit 4; }
take ends
PATH=$TEX:/usr/bin:/bin nice -n 10 $PY -I -B play_ends_manim.py play_ends_manim.json >> run.log 2>&1
echo "ends rc=$? $(date -u +%FT%TZ)" >> run.log
give
ROWSLOCK=$L HOLDCHECK=$PWD/host_hold.py HOLDHOST=palladion-cpu LOADMAX=48 DFMIN_GB=50 BUDGET_MULT=1 REFROOT=$B/ref \
  SCRATCHDIR=scratch TEXBIN=$TEX nice -n 10 $PY -I -B drive-playreads.py $B/tree playreads.jsonl playreads 1 1000000 \
  pick-opt1-refused.json >> run.log 2>&1 &
D=$!
echo "driver pid $D" >> run.log
wait $D
echo "driver rc=$? $(date -u +%FT%TZ)" >> run.log
python3 score.py playreads.jsonl pick-opt1-refused.json > summary.txt 2> exposure.json
rm -rf $PALLADION_RUNTIME_DIR
echo "done $(date -u +%FT%TZ)" >> run.log
