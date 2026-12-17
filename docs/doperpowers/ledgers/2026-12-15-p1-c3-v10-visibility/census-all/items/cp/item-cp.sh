#!/bin/bash
# Queue item "cp" on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: the copies facts
# recorder, CE-side; no SDK head (admit-cp.py: census + cp_hooks.py) over the 793 exact-pass scenes (ratio-pick.json),
# width 4 under the guards, then its facts-only summary split by lists/s605.jsonl and lists/s589.jsonl. Resumable.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkrider.py admit-census.py admit-cp.py cp_hooks.py >> item-cp.log 2>&1
echo "$(date -u +%FT%TZ) cp start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16)," \
  "admit-cp.py $(sha256sum admit-cp.py | cut -c1-16)" >> item-cp.log
MODE=cp ./start-census.sh cp.jsonl 4 ratio-pick.json $REV
nice -n 10 python3 -I cp_facts_summary.py cp.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl lists/s589.jsonl \
  cp-facts-summary.md >> item-cp.log 2>&1
echo "$(date -u +%FT%TZ) cp done" >> item-cp.log
