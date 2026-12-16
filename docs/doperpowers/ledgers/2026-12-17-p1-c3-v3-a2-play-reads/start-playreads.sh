#!/bin/bash
# The (a2) cut's palladion-cpu run (C3 V3, 2026-12-17), under the C3 rows lock: the planted validation of
# playreads.py, the proved list's CE record (play_ends_manim.py), then playreads over the (a2) builds at width 1.
# Each starts below a one-minute load of 48 at nice 10 with the pinned env; run.log has each step's line; the
# driver's pid is in run.log ("driver pid"); touching PAUSE here stops new units (those in flight finish).
cd $HOME/c1/c3-v3-a2cut || exit 1
B=$HOME/c1/c3-v10-suspension
export B PALLADION_RUNTIME_DIR=$(mktemp -d $HOME/c1/c3-v3-a2cut/rt.XXXX)
chmod 700 $PALLADION_RUNTIME_DIR
exec flock $HOME/c1/c3-rows.lock bash -c '
PY=$B/env/bin/python
TEX=$B/.TinyTeX/bin/x86_64-linux
echo "queue lock taken $(date -u +%FT%TZ)" >> run.log
while :; do l=$(cut -d" " -f1 /proc/loadavg); awk -v l=$l "BEGIN{exit !(l<48)}" && break; sleep 30; done
echo "start at load $l $(date -u +%FT%TZ)" >> run.log
mkdir -p planted-media
PATH=$TEX:/usr/bin:/bin nice -n 10 $PY -I -B playreads.py $PWD planted-media x planted.jsonl planted >> run.log 2>&1
echo "planted rc=$? $(date -u +%FT%TZ)" >> run.log
python3 -c "
import json, sys
rows = [json.loads(l) for l in open(\"planted.jsonl\")]
bad = [r[\"scene\"] for r in rows if r[\"want\"] != r[\"got\"]]
print(\"planted\", len(rows), \"bad\", bad)
sys.exit(1 if bad or len(rows) != 10 else 0)" >> run.log 2>&1 || { echo "planted failed: stop $(date -u +%FT%TZ)" >> run.log; rm -rf $PALLADION_RUNTIME_DIR; exit 4; }
PATH=$TEX:/usr/bin:/bin nice -n 10 $PY -I -B play_ends_manim.py play_ends_manim.json >> run.log 2>&1
echo "ends rc=$? $(date -u +%FT%TZ)" >> run.log
LOADMAX=48 DFMIN_GB=50 BUDGET_MULT=1 REFROOT=$B/ref SCRATCHDIR=scratch TEXBIN=$TEX \
  nice -n 10 $PY -I -B drive-playreads.py $B/tree playreads.jsonl playreads 1 1000000 pick-a2-builds.json >> run.log 2>&1 &
D=$!
echo "driver pid $D" >> run.log
wait $D
echo "driver rc=$? $(date -u +%FT%TZ)" >> run.log
python3 summarize.py playreads.jsonl pick-a2-builds.json > summary.txt 2>&1
rm -rf $PALLADION_RUNTIME_DIR
echo "done $(date -u +%FT%TZ)" >> run.log
'
