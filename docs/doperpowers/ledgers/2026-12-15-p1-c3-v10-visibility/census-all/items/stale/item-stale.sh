#!/bin/bash
# Queue item "stale" on palladion-cpu (M1 for V10 and V11, C3, 2026-12-17), run whole under queue-item.sh: the
# stale-at-play probe (admit-stale.py: census + stale_hooks.py) over the 793 exact-pass scenes (ratio-pick.json),
# width 4 under the guards, then its summary against item 5's ratio.jsonl for builds today. Resumable.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkrider.py admit-census.py admit-stale.py stale_hooks.py >> item-stale.log 2>&1
echo "$(date -u +%FT%TZ) stale start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16)" >> item-stale.log
MODE=stale ./start-census.sh stale.jsonl 4 ratio-pick.json $REV
nice -n 10 python3 -I stale_summary.py stale.jsonl sum-settled-verdicts.jsonl admit_summary.py ratio_summary.py \
  ratio.jsonl stale-summary.md >> item-stale.log 2>&1
echo "$(date -u +%FT%TZ) stale done" >> item-stale.log
