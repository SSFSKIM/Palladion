#!/bin/bash
# Queue item "nc" on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: the
# nested co-write mirror (admit-nc.py: census + nc_hooks.py) over the 793 exact-pass scenes (ratio-pick.json),
# width 4 under the guards, then its summary split by the 605 and 589 of item 5's ratio.jsonl. Resumable.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkrider.py admit-census.py admit-nc.py nc_hooks.py >> item-nc.log 2>&1
echo "$(date -u +%FT%TZ) nc start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16)" >> item-nc.log
MODE=nc ./start-census.sh nc.jsonl 4 ratio-pick.json $REV
nice -n 10 python3 -I nc_summary.py nc.jsonl sum-settled-verdicts.jsonl admit_summary.py ratio_summary.py \
  ratio.jsonl nc-summary.md nc-flags.jsonl >> item-nc.log 2>&1
echo "$(date -u +%FT%TZ) nc done" >> item-nc.log
