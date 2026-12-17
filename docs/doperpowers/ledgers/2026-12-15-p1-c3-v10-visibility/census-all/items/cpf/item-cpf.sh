#!/bin/bash
# Queue item "cpf" on palladion-cpu (M1 for V10 and V5, C3, 2026-12-17), run whole under queue-item.sh: the copies facts
# recorder, CE-side; no SDK head, rerun at each scene's own fps (mkriderfps.py: admit-census.py + cp_hooks.py, with
# subject and target trees, carriers marked and placed, stop trees) over the 793 (ratio-pick.json; FPS_MAP from
# fps793.jsonl), width 8 under the guards; then its facts summary and the subject table against the 30 fps run.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
export WIDTH_GUARD=1
python3 -I mkriderfps.py admit-census.py admit-cpf.py cp_hooks.py >> item-cpf.log 2>&1
echo "$(date -u +%FT%TZ) cpf start, origin/main $REV, pick $(sha256sum ratio-pick.json | cut -c1-16), fps map" \
  "$(sha256sum fps793-map.json | cut -c1-16)" >> item-cpf.log
FPS_MAP=$PWD/fps793-map.json MODE=cpf ./start-census.sh cpf.jsonl 8 ratio-pick.json $REV
nice -n 10 python3 -I cp_facts_summary.py cpf.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl lists/s589.jsonl \
  cpf-facts-summary.md > /dev/null 2>> item-cpf.log
nice -n 10 python3 -I cpf_subjects.py cpf.jsonl cp.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl lists/s589.jsonl \
  cpf-subjects.jsonl cpf-subjects.md >> item-cpf.log 2>&1
echo "$(date -u +%FT%TZ) cpf done" >> item-cpf.log
