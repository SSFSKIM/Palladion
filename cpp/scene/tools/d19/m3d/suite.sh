#!/bin/bash
# suite.sh (C12 N1 M3d), launched detached with nice 10 through tools/on: untimed, M3d's checks on palladion-cpu in this checkout: the release build of N1's targets, then the
# pld_scene tests with the self-check off and on (the readers' census included). Done-marker .m3d/suite-done.
set -u
cd "$(dirname "$0")/../../../../.." || exit 1
mkdir -p .m3d  # logs (not tracked)
export PALLADION_RUNTIME_DIR=$PWD/.m3d/runtime-suite; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
rm -f .m3d/suite-done
echo "start $(date -u +%T) at $(cat .pld-sync-commit) load $(cut -d' ' -f1 /proc/loadavg)"
cmake --preset release > .m3d/configure.log 2>&1 || { echo "configure failed"; echo 2 > .m3d/suite-done; exit 2; }
cmake --build --preset release --target pld-scene pld_scene_test pld_scene_corpus_test pld_scene_sparse_test pld_scene_tool_test pld_scene_math_census_test pld_scene_key_contract_test -- -j16 -l 48 > .m3d/build.log 2>&1
rc=$?; tail -1 .m3d/build.log; echo "build rc $rc $(date -u +%T)"
[ $rc = 0 ] || { echo $rc > .m3d/suite-done; exit $rc; }
ls -l --time-style=+%FT%TZ build/release/bin/pld-scene
(cd build/release && PALLADION_SELF_CHECK=0 ctest -R pld_scene -j 8 --output-on-failure > ../../.m3d/ctest-off.log 2>&1); off=$?
echo "self-check off rc $off $(date -u +%T): $(grep -E 'tests passed|tests failed' .m3d/ctest-off.log)"
(cd build/release && PALLADION_SELF_CHECK=1 ctest -R pld_scene -j 8 --output-on-failure > ../../.m3d/ctest-on.log 2>&1); on=$?
echo "self-check on rc $on $(date -u +%T): $(grep -E 'tests passed|tests failed' .m3d/ctest-on.log)"
echo $((off + on)) > .m3d/suite-done || exit 1
exit $((off + on))
