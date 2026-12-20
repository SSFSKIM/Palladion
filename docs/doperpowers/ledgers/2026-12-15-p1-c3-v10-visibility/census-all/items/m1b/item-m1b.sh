#!/bin/bash
# Queue item "m1b" on palladion-cpu (M1 for V10 and V5, C3, 2026-12-17), run whole under queue-item.sh: M1b's mirror at
# c3/v5-m1b-r7 64d96ec8a. The leaf facts (admit-m1b.py: census + m1b_hooks.py) over the 793 exact-pass scenes
# (ratio-pick.json), width 4, then the reads (admit-m1bx.py: census + a5_hooks.py + m1b_hooks.py + m1b_reads.py) over
# every file of the baked route's 3 scenes (m1b-baked-pick.json), width 2, both under the guards; then the summary.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkrider.py admit-census.py admit-m1b.py m1b_hooks.py >> item-m1b.log 2>&1
python3 -I mkrider.py admit-census.py admit-m1bx.py a5_hooks.py m1b_hooks.py m1b_reads.py >> item-m1b.log 2>&1
python3 -I -c "
import json
pop = json.load(open('pop/population.json'))['entries']
baked = {json.loads(l)['scene'] for l in open('m1b-routes.jsonl') if json.loads(l)['route'] == 'bake'}
kept = json.load(open('pop/population.json'))['kept']
pick = [[e[0], e[1], [e[2]]] for e in pop if '|'.join(kept[e[3]]) in baked]
json.dump(pick, open('m1b-baked-pick.json', 'w'))
print('baked pick', len(baked), 'scenes', len(pick), 'files')" >> item-m1b.log 2>&1
echo "$(date -u +%FT%TZ) m1b start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16), baked pick" \
  "$(sha256sum m1b-baked-pick.json | cut -c1-16), head c3/v5-m1b-r7 64d96ec8a" >> item-m1b.log
MODE=m1b ./start-census.sh m1b.jsonl 4 ratio-pick.json $REV
MODE=m1bx ./start-census.sh m1bx.jsonl 2 m1b-baked-pick.json $REV
nice -n 10 python3 -I m1b_summary.py m1b.jsonl m1bx.jsonl m1b-routes.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl \
  lists/s589.jsonl pop/population.json m1b-summary.md m1b-scenes.jsonl >> item-m1b.log 2>&1
echo "$(date -u +%FT%TZ) m1b done" >> item-m1b.log
