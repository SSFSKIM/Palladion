#!/bin/bash
# The solve prototype's census (the scratch head, scratch branch c3/v3-solve-proto) on palladion-cpu, only on
# C3's word. Tree ~/c1/c3-v3-solve-proto (a git archive); detached in a session of its own (start.sh),
# its pid its pgid; signal.sh STOP|CONT by pid within that group.
set -u
N=${N:-4}
T=$HOME/c1/c3-v3-solve-proto; W=$HOME/c1/c3-v3-solve-proto-run7
mkdir -p $W/rt; export PALLADION_RUNTIME_DIR=$W/rt
export PALLADION_PLD_IR=$HOME/c1/c3-v3-solve-proto/build/release/cpp/ir/pld-ir PATH=$HOME/c1/c3-v3-add-rule/build/release/bin:$PATH
export PALLADION_TYPESET_TOOL=$HOME/c1/c3-v3-add-rule/build/release/bin/pld-measure
E="nice -n 19 tools/env python3"
cd $T; echo "start $(date -u +%T) N=$N"
$E -m palladion.timeline.tests.solveproto_corpus $W/corpus.jsonl > $W/corpus.log 2>&1; echo "CORPUS $? $(date -u +%T)"
$E -m palladion.timeline.tests.solveproto_examples > $W/examples.jsonl 2> $W/examples.err; echo "EXAMPLES $? $(date -u +%T)"
find python/palladion -name 'test_*.py' -path '*/tests/*' | sort > $W/files.txt
split -n r/$N -d $W/files.txt $W/part.
for p in $W/part.*; do k=${p##*.}
  SOLVE_DIR=$W/out.$k $E -m pytest -q -p no:cacheprovider -p palladion.timeline.tests.solveproto_plugin $(cat $p) > $W/suite.$k.txt 2>&1 &
done; wait; echo "SUITE $(date -u +%T)"
SOLVE_DIR=$W/out_natives $E -m pytest -q -p no:cacheprovider -p palladion.timeline.tests.solveproto_plugin python/palladion/timeline/tests/listcensus/natives.py > $W/natives.txt 2>&1; echo "NATIVES $? $(date -u +%T)"
$E -m pytest -q -p no:cacheprovider python/palladion/timeline/tests/test_solve_proto.py > $W/own.txt 2>&1; echo "OWN $? $(date -u +%T)"
echo DONE
