#!/bin/bash
# Queue item "m1bx2" on palladion-cpu (M1 for V10 and V5, C3, 2026-12-17), run whole under queue-item.sh: item m1b's read
# run reached only 1 of the baked route's 5 files (its pick matched population.json's group key, not the kept file), so
# this resumes m1bx.jsonl over all 5 (m1b-baked-pick.json rebuilt through population.json's kept map), width 2, then
# reruns the summary.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I -c "
import json
pop = json.load(open('pop/population.json'))
baked = {json.loads(l)['scene'] for l in open('m1b-routes.jsonl') if json.loads(l)['route'] == 'bake'}
pick = [[e[0], e[1], [e[2]]] for e in pop['entries'] if '|'.join(pop['kept'][e[3]]) in baked]
json.dump(pick, open('m1b-baked-pick.json', 'w'))
print('baked pick', len(baked), 'scenes', len(pick), 'files')" >> item-m1b.log 2>&1
echo "$(date -u +%FT%TZ) m1bx2 start, origin/main $REV, baked pick $(sha256sum m1b-baked-pick.json | cut -c1-16)," \
  "admit-m1bx.py $(sha256sum admit-m1bx.py | cut -c1-16)" >> item-m1b.log
MODE=m1bx ./start-census.sh m1bx.jsonl 2 m1b-baked-pick.json $REV
nice -n 10 python3 -I m1b_summary.py m1b.jsonl m1bx.jsonl m1b-routes.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl \
  lists/s589.jsonl pop/population.json m1b-summary.md m1b-scenes.jsonl >> item-m1b.log 2>&1
echo "$(date -u +%FT%TZ) m1bx2 done" >> item-m1b.log
