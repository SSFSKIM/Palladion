#!/bin/bash
# Queue item "rfps" on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: the own-fps rerun of
# the 793 exact-pass scenes (ratio-pick.json) under item 5's ratio rider with each scene's own fps (admit-rfps.py,
# mkrfps.py; FPS_MAP from fps793.jsonl), width 8 under the guards; then census_summary.py on the own-fps record
# (sum-rfps/), compacted, and rfps_diff.py against the 30 fps census, the lists of record and the route split.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkrfps.py admit-census.py ratio_hooks.py admit-rfps.py >> item-rfps.log 2>&1
python3 -I -c "
import json
m = {json.loads(l)['scene']: json.loads(l)['fps'] for l in open('fps793.jsonl')}
json.dump(m, open('fps793-map.json', 'w'))
print('fps map', len(m))" >> item-rfps.log 2>&1
echo "$(date -u +%FT%TZ) rfps start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16), fps map" \
  "$(sha256sum fps793-map.json | cut -c1-16)" >> item-rfps.log
FPS_MAP=$PWD/fps793-map.json MODE=rfps ./start-census.sh rfps.jsonl 8 ratio-pick.json $REV
echo "$(date -u +%FT%TZ) rfps run done, $(grep -c '"t": "unit"' rfps.jsonl) units" >> item-rfps.log
nice -n 10 python3 -I census_summary.py rfps.jsonl plain.jsonl pop/population.json p1-scenes.json glyphs_all.jsonl \
  admit_summary.py sum-rfps > /dev/null 2>> item-rfps.log
nice -n 10 python3 -I compact.py sum-rfps/verdicts.jsonl rfps-verdicts.jsonl >> item-rfps.log 2>&1
nice -n 10 python3 -I rfps_diff.py sum-settled-verdicts.jsonl rfps-verdicts.jsonl rfps.jsonl lists/s605.jsonl \
  lists/s589.jsonl m1b-routes.jsonl fps793.jsonl fps-exposure.jsonl admit_summary.py ratio_summary.py rfps-out \
  >> item-rfps.log 2>&1
echo "$(date -u +%FT%TZ) rfps done" >> item-rfps.log
