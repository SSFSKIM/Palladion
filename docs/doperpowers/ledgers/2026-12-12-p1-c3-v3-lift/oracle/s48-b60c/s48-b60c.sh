#!/bin/bash
# The 48-case check: V3's stage-C rows (stagec-21.txt and stagec-f8bf-moved.txt, 46 recorded cases on both routes)
# and the two hand cases, per frame, b60c79f4b (H, the landed thirty-first) and trunk f6c5ee23c each against the pinned Manim. Holds the load
# gate itself (one-minute load below 48, 40 GB free, read just before the start), runs niced, writes DONE with
# the exit code. Output is a few MB, in ~/c1/v10-oracle/s48/.
D=$HOME/c1/c3-v10-s48h/s48-b60c; mkdir -p $D; cd $HOME/c1/c3-v10-s48h/src
trap 'echo $? > $D/DONE' EXIT
set -e
until l=$(cut -d" " -f1 /proc/loadavg); a=$(df -BG --output=avail ~ | tail -1 | tr -dc 0-9)
      awk -v l=$l 'BEGIN{exit !(l<48)}' && [ "$a" -ge 40 ]; do echo "held: load $l, ${a}G free, $(date -u +%TZ)" >> $D/log; sleep 30; done
echo "start at load $l, ${a}G free, $(date -u +%FT%TZ)" >> $D/log
N="nice -n 10"; V=$HOME/c1/c3-v10-s48h; H=$HOME/c1/v10-s48; T=$H/python/palladion/timeline/tests
PI=$H/build/release/cpp/ir/pld-ir; TPI=$V/trunk/build/release/cpp/ir/pld-ir; ENVPY="$H/tools/env python3"
MPY=$HOME/c1/c3-v10-suspension/env/bin/python
MANIM="env -i HOME=$HOME PATH=/usr/bin:/bin PYTHONHASHSEED=0 $MPY"
$N $MANIM -P -s -W ignore fade21m.py release $T s48.txt $D/rel.json >> $D/log 2>&1
$N $ENVPY -W ignore fade21m.py sdk $T s48.txt $D/head.json $H/python $PI >> $D/log 2>&1
$N $ENVPY -W ignore fade21m.py sdk $T s48.txt $D/trunk.json $V/trunk/python $TPI >> $D/log 2>&1
$N $MANIM -I -W ignore release.py --cases hand.jsonl --out $D/hand.rel.jsonl --workers 2 >> $D/log 2>&1
$N $ENVPY -W ignore adapter.py --head $H/python --adapter list --cases hand.jsonl --out $D/hand.head.jsonl --pld-ir $PI --workers 2 >> $D/log 2>&1
$N $ENVPY -W ignore adapter.py --head $V/trunk/python --adapter list --cases hand.jsonl --out $D/hand.trunk.jsonl --pld-ir $TPI --workers 2 >> $D/log 2>&1
python3 abc48.py $T s48.txt $D > $D/abc.md
echo "done $(date -u +%FT%TZ)" >> $D/log
