#!/bin/bash
# C3 V7 head B after merging A2 (7f363f177 and on): the release build; the eval, scene and curve suites; the Python
# plot and creation tests; then B2 (every case, trunk 7444e3931 against the head) and B5's composite frames on the
# head. Starts only once the one-minute load reads below 60 (reread every 30 s); writes post.done with the exit code.
# Host layout: b2_frames.py, b2_wires.py and the readings in ~/c1/c3-v7-plot-reveal-b2, b5_poles.py under its poles/.
set -u
HD=$HOME/c1/c3-v7-plot-reveal
D=$HOME/c1/c3-v7-plot-reveal-b2
TR=$HOME/c1/c3-v7-sampled-lift
wait_load() {
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg)
    if awk "BEGIN{exit !($l<60)}"; then break; fi
    echo "$(date -u +%FT%TZ) load $l: waiting"
    sleep 30
  done
  echo "$(date -u +%FT%TZ) $1 start-load $l"
}
cd "$HD" || { echo 9 > "$D/post.done"; exit 1; }
echo "tree $(cat .pld-sync-commit)"
wait_load build
nice -n 10 cmake --build --preset release ${PALLADION_BUILD_LOAD:+-- -l $PALLADION_BUILD_LOAD} 2>&1 | tail -3
eb=${PIPESTATUS[0]}
echo "build exit $eb"
[ "$eb" = 0 ] || { echo "$eb" > "$D/post.done"; exit 1; }
wait_load ctest
nice -n 10 ctest --preset release -R "^pld_(eval|scene|curve)" -j4 --output-on-failure 2>&1 | tail -30
ec=${PIPESTATUS[0]}
wait_load pytest
export PALLADION_RUNTIME_DIR=$(mktemp -d /tmp/pldrt.XXXXXX)
PALLADION_REQUIRE_PLD_IR=1 nice -n 10 tools/env python3 -m pytest -q -n 4 python/palladion/plot/tests \
  python/palladion/animation/tests/test_creation.py 2>&1 | tail -6
ep=${PIPESTATUS[0]}
tools/env palladion daemon stop >/dev/null 2>&1
rm -rf "$PALLADION_RUNTIME_DIR"
cd "$D"
wait_load b2
nice -n 10 $HD/tools/env python3 b2_frames.py $TR $HD e6b_engine.json e6_release.json out-post
e2=$?
nice -n 10 $HD/tools/env python3 poles/b5_poles.py $HD head r8_release.json out-b5
e5=$?
echo "$(date -u +%FT%TZ) exits build $eb ctest $ec pytest $ep b2 $e2 b5 $e5"
echo $((eb | ec | ep | e2 | e5)) > "$D/post.done"
