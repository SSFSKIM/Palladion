#!/bin/bash
# Queue item 6 on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: the redraw fingerprint
# run with the creation tagging, over the 1,928 always_redraw scenes at each scene's own fps (fps-map.json), width 8
# under the guards (down to 4 for good once the five-minute load is over 40; a load under 48, no live host hold and no
# fp.jsonl.PAUSE before each unit). Resumable: rerun this script after a stop and it skips the units done.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1 FPS_MAP=$PWD/fps-map.json
python3 -I mkfp.py admit-census.py fp_hooks.py admit-fp.py >> item6.log 2>&1
echo "$(date -u +%FT%TZ) item 6 start, origin/main $REV, $(df -BG --output=avail $HOME | tail -1 | tr -d ' ') free" >> item6.log
MODE=fp ./start-census.sh fp.jsonl 8 fp-pick.json $REV
echo "$(date -u +%FT%TZ) item 6 done" >> item6.log
