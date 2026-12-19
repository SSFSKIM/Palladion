#!/bin/bash
# Queue item "regen-tables" on palladion-cpu (M1 for V10, C3, 2026-12-17), run whole under queue-item.sh: rewrites three
# summaries from their kept records, no CE run. fpsexp.py and cpf_subjects.py write their split tables with one column
# per group (the old header had two columns, so a Markdown renderer dropped the 605 and rest cells); m1b_summary.py names
# the rate CE ran at (M1B_CLOCK), which m1bf-summary.md first gave as 30 fps. Each .jsonl these write is unchanged.
cd $HOME/c1/c3-v10-m1 || exit 1
nice -n 10 python3 -I fpsexp.py census.jsonl,census-rerun.jsonl sum-settled-verdicts.jsonl fps793.jsonl lists/s605.jsonl \
  lists/s589.jsonl fps-exposure.jsonl fps-exposure.md > /dev/null || exit 1
nice -n 10 python3 -I cpf_subjects.py cpf.jsonl cp.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl lists/s589.jsonl \
  cpf-subjects.jsonl cpf-subjects.md > /dev/null || exit 1
M1B_CLOCK="each scene's own fps (fps793-map.json, set by mkriderfps.py)" nice -n 10 python3 -I m1b_summary.py m1bf.jsonl \
  m1bxf.jsonl rfps-out/routes-own-fps.jsonl sum-settled-verdicts.jsonl lists/s605.jsonl lists/s589.jsonl \
  pop/population.json m1bf-summary.md m1bf-scenes.jsonl > /dev/null
