#!/bin/bash
# C3 V7 head B at f7a962182 (A2 at 2e89090bb merged): configure where no build/ is left, the release build, the eval,
# scene and curve suites, the Python plot and creation tests, then B2 (every case) and B5's composite frames against
# trunk = main cbdcfcf9a (~/c1/c3-v7-main-base, built by A2's main_base.sh; 7444e3931's tree was removed for disk),
# and the reversed-trim check of every package they built. Each stage starts only once the one-minute load reads
# below 48 (C3's rule; reread every 30 s); writes post.done with the exit code (6: the trunk tree is not ready, 7: disk short).
# Host layout: b2_frames.py, b2_wires.py and the readings in ~/c1/c3-v7-plot-reveal-b2, the rest under its poles/.
set -u
HD=$HOME/c1/c3-v7-plot-reveal
D=$HOME/c1/c3-v7-plot-reveal-b2
TR=$HOME/c1/c3-v7-main-base
HEAD_SHA=f7a962182c4541225f8e46ceb8dd498b1829303d
TRUNK_SHA=cbdcfcf9ad2e7270d11fef2667ad36d78b821a02
wait_load() {
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg)
    if awk "BEGIN{exit !($l<48)}"; then break; fi
    echo "$(date -u +%FT%TZ) load $l: waiting"
    sleep 30
  done
  echo "$(date -u +%FT%TZ) $1 start-load $l"
}
finish() { echo "$1" > "$D/post.done"; exit 1; }
cd "$HD" || finish 9
echo "tree $(cat .pld-sync-commit)"
[ "$(cat .pld-sync-commit)" = "$HEAD_SHA" ] || { echo "head tree is not $HEAD_SHA"; finish 9; }
[ "$(cat $TR/.pld-sync-commit 2>/dev/null)" = "$TRUNK_SHA" ] && [ -x $TR/build/release/cpp/ir/pld-ir ] \
  && [ -x $TR/build/release/bin/pld-overlay-pdl ] && [ -x $TR/build/release/bin/pld-tier0 ] \
  || { echo "trunk tree $TR is not $TRUNK_SHA built"; finish 6; }
free=$(df -BG --output=avail /home | tail -1 | tr -dc 0-9)
echo "disk: ${free} GB free on /home"
[ "$free" -ge 55 ] || { echo "under the 50 GB floor plus a build"; finish 7; }
wait_load configure
if [ ! -f build/release/build.ninja ]; then
  nice -n 10 tools/env cmake --preset release > "$D/configure.log" 2>&1
  e=$?
  echo "configure exit $e"
  [ "$e" = 0 ] || { tail -5 "$D/configure.log"; finish "$e"; }
fi
wait_load build
PALLADION_SCCACHE_NICE=10 nice -n 10 tools/env cmake --build --preset release -j 8 \
  ${PALLADION_BUILD_LOAD:+-- -l $PALLADION_BUILD_LOAD} > "$D/build.log" 2>&1
eb=$?
tail -3 "$D/build.log"
echo "build exit $eb; disk after: $(df -BG --output=avail /home | tail -1 | tr -dc 0-9) GB free"
[ "$eb" = 0 ] || finish "$eb"
wait_load ctest
nice -n 10 tools/env ctest --preset release -R "^pld_(eval|scene|curve)" -j4 --output-on-failure > "$D/ctest.log" 2>&1
ec=$?
grep -E "tests passed|FAILED|Failure" "$D/ctest.log" | head -20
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
nice -n 10 $TR/tools/env python3 poles/b5_poles.py $TR trunk r8_release.json out-b5
e5t=$?
nice -n 10 $HD/tools/env python3 poles/b5_poles.py $HD head r8_release.json out-b5
e5=$?
echo "== reversed-trim check (trunk's packages by trunk's pld-ir, the head's by the head's)"
nice -n 10 $HD/tools/env python3 poles/trims_check.py $TR/build/release/cpp/ir/pld-ir 0:241 out-post/trunk/*.pldn out-b5/trunk_*.pldn
et=$?
nice -n 10 $HD/tools/env python3 poles/trims_check.py $HD/build/release/cpp/ir/pld-ir 0:241 out-post/head/*.pldn out-b5/head_*.pldn
eh=$?
echo "$(date -u +%FT%TZ) exits build $eb ctest $ec pytest $ep b2 $e2 b5 trunk $e5t head $e5 trims trunk $et head $eh"
echo $((eb | ec | ep | e2 | e5t | e5 | et | eh)) > "$D/post.done"
