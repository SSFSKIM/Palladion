#!/bin/bash
# Queue item 5 on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: the ratio rerun of the
# 793 exact-pass scenes under admit-ratio.py, width 4 (down to 4 is the guard's floor anyway), then its summary.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkratio.py admit-census.py ratio_hooks.py admit-ratio.py >> item5.log 2>&1
echo "$(date -u +%FT%TZ) item 5 start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16)" >> item5.log
MODE=ratio ./start-census.sh ratio.jsonl 4 ratio-pick.json $REV
nice -n 10 python3 -I ratio_summary.py ratio.jsonl sum-settled-verdicts.jsonl admit_summary.py ratio-summary.md \
  >> item5.log 2>&1
echo "$(date -u +%FT%TZ) item 5 done" >> item5.log
