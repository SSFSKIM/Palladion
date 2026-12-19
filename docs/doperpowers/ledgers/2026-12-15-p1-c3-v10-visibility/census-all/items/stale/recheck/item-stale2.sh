#!/bin/bash
# Queue item "stale2" on palladion-cpu (M1 for V10 and V11, C3, 2026-12-17), run whole under queue-item.sh: the
# stale re-check (admit-stale2.py: census + stale_hooks.py + stale2_hooks.py) over the scenes behind the stale run's
# probed plays, S13_TwoKindsOfForce's 3 files first (stale2-pick.json), width 2 under the guards, then its summary.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkrider.py admit-census.py admit-stale2.py stale_hooks.py stale2_hooks.py >> item-stale2.log 2>&1
echo "$(date -u +%FT%TZ) stale2 start, origin/main $REV, pick $(sha256sum stale2-pick.json | cut -c1-16)" >> item-stale2.log
MODE=stale2 ./start-census.sh stale2.jsonl 2 stale2-pick.json $REV
nice -n 10 python3 -I stale2_summary.py stale2.jsonl stale2-summary.md >> item-stale2.log 2>&1
echo "$(date -u +%FT%TZ) stale2 done" >> item-stale2.log
