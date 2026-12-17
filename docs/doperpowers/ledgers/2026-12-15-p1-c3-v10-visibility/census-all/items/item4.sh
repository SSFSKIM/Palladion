#!/bin/bash
# Queue item 4 on palladion-cpu (M1 for V10 and V13, C3, 2026-12-17), run whole under queue-item.sh: V13's Unit A over
# the census mirror, two pick runs with fresh outputs: the 29 core scenes (core-pick.json), then the census
# candidates (unit_a_runs.py pick over census.jsonl, with their cohorts). Rider: unit_a.py's patch of admit-census.py.
cd $HOME/c1/c3-v10-m1 || exit 1
REV=$1
log() { echo "$(date -u +%FT%TZ) $*" >> item4.log; }
export WIDTH_GUARD=1
rm -f admit-unita.py && python3 -I unit_a.py admit-census.py admit-unita.py && sha256sum admit-unita.py >> item4.log
log "item 4 start, origin/main $REV, load $(cut -d' ' -f1 /proc/loadavg)"
MODE=unita ./start-census.sh unita-core.jsonl 8 core-pick.json $REV; log "core run done"
nice -n 10 python3 -I unit_a_runs.py pick census.jsonl pop/population.json admit_summary.py unit_a.py \
  unita-cand-pick.json >> item4.log 2>&1; log "candidate pick exit $?"
MODE=unita ./start-census.sh unita-cand.jsonl 8 unita-cand-pick.json $REV; log "candidate run done"
nice -n 10 python3 -I unit_a_runs.py summary unita-core.jsonl pop/population.json admit_summary.py unit_a.py - \
  unita-core.md >> item4.log 2>&1
nice -n 10 python3 -I unit_a_runs.py summary unita-cand.jsonl pop/population.json admit_summary.py unit_a.py \
  unita-cand-pick.cohorts.json unita-cand.md >> item4.log 2>&1
log "item 4 done, load $(cut -d' ' -f1 /proc/loadavg)"
