#!/bin/bash
# Queue item "morph" on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: V5's morph branch
# mirror (admit-morph.py: census + ratio_hooks.py + morph_hooks.py) over the 793 exact-pass scenes (ratio-pick.json),
# width 4 under the guards, then its summary. Resumable: rerun after a stop and it skips the units done.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkmorph.py admit-census.py ratio_hooks.py morph_hooks.py admit-morph.py >> item-morph.log 2>&1
echo "$(date -u +%FT%TZ) morph start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16)" >> item-morph.log
MODE=morph ./start-census.sh morph.jsonl 4 ratio-pick.json $REV
nice -n 10 python3 -I morph_summary.py morph.jsonl sum-settled-verdicts.jsonl admit_summary.py ratio_summary.py \
  morph-summary.md >> item-morph.log 2>&1
echo "$(date -u +%FT%TZ) morph done" >> item-morph.log
