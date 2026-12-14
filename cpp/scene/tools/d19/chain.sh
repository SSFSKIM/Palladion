#!/bin/bash
# D19's (C12 N1 M3c) untimed chain: on palladion-cpu under the standing arrangement (16 CPUs by
# taskset, nice 10 from the launch, own runtime directory, the load and disk gate before every step,
# each printing its line), and the mini's preparation for the measured line. Data, packages and
# logs go under the checkout's .m3c/ (not tracked); M3C_OUT names the output directory.
# Usage, inside tools/env, launched detached through tools/on --no-sync:
#   bash cpp/scene/tools/d19/detach.sh .m3c/chainN.log nice -n 10 bash cpp/scene/tools/d19/chain.sh <step>...
# Steps: base (M3b's pld-scene at 09983751b in ../c12-n1-m3c-base), release, packages (M3b's set,
# copied read-only from ../c12-n1-m3b/pk-m3b), regimes, open, cost, allmodes, sanitize, tsan;
# mini-build and tilings on the mini.
set -u
cd "$(dirname "$0")/../../../.."
ROOT=$PWD
OUT=${M3C_OUT:-$ROOT/.m3c/out}; case $OUT in /*) ;; *) OUT=$ROOT/$OUT ;; esac; mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR=$ROOT/.m3c/runtime; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
PK=$ROOT/.m3c/pk
JOBS=${M3C_JOBS:-16}  # build jobs (a host shared with others sets fewer)
if [ "$(uname -s)" = Darwin ]; then  # the mini: no taskset; its gate is the line's (load below 4)
  TS=""; LIMIT=4
  load_now() { sysctl -n vm.loadavg | awk '{print $2}'; }
  free_now() { df -g "$ROOT" | tail -1 | awk '{print $4}'; }
else
  TS="taskset -c 0-15"; LIMIT=${M3C_LOAD_LIMIT:-32}
  [ "$(nproc)" -lt 16 ] && TS=""
  load_now() { cut -d' ' -f1 /proc/loadavg; }
  free_now() { df -BG --output=avail "$ROOT" | tail -1 | tr -dc 0-9; }
fi
log() { echo "[$(date -u +%H:%M:%SZ)] $*"; }
gate() {  # waits up to 30 minutes for a one-minute load below LIMIT and 40 GB free; else exits with 3
  for i in $(seq 1 60); do
    load=$(load_now); free=$(free_now)
    if awk -v l="$load" -v m="$LIMIT" 'BEGIN{exit !(l < m)}' && [ "$free" -ge 40 ]; then
      log "gate ok: load $load, ${free} GB free"; return 0
    fi
    [ "$free" -lt 40 ] && { log "gate: ${free} GB free, under 40: stopping"; sync; exit 3; }
    [ "$i" = 1 ] && log "gate: load $load, waiting"
    sleep 30
  done
  log "gate: load $load after 30 minutes: stopping"; sync; exit 3
}
TARGETS="pld_scene_test pld_scene_key_contract_test pld_scene_corpus_test pld_scene_sparse_test pld_scene_tool_test pld_scene_math_census_test pld-scene"
step() {
  case "$1" in
    scene-build)  # N1's targets only, incremental (the first run configures)
      gate; log "scene-build: $TARGETS"
      { [ -f build/release/build.ninja ] || $TS cmake --preset release > "$OUT/release-configure.log" 2>&1; } &&
      $TS cmake --build --preset release --target $TARGETS -- -j$JOBS -l 48 > "$OUT/scene-build.log" 2>&1
      rc=$?; echo "  rc $rc"; grep -c "warning:" "$OUT/scene-build.log" | sed 's/^/  warning lines: /'
      [ $rc = 0 ] || { grep -E "error:|FAILED" "$OUT/scene-build.log" | head -30; return 1; } ;;
    retake-prep)  # before the retake, untimed: the packages it reads hashed (compared by hand with the
      # build hosts' and the MacBook's), C3's five checked present, and the lever binary built
      log "retake-prep: packages in ${M3C_PK:-../c12-n1-m3c/.m3c/pk} and ../c12-n1-m3b/pk-m3b/cc"
      (cd "${M3C_PK:-../c12-n1-m3c/.m3c/pk}" && sha256sum *.pldn) > "$OUT/retake-pk-sha256.txt"; wc -l < "$OUT/retake-pk-sha256.txt"
      for n in cost_plotscut_still cost_plotscut_pan cost_plotsxcut_still cost_plotsxcut_pan create_plot_sampled; do
        f=../c12-n1-m3b/pk-m3b/cc/$n.pldn; [ -s "$f" ] && sha256sum "$f" || echo "  MISSING: $f"
      done | tee -a "$OUT/retake-pk-sha256.txt"
      gate; log "retake-prep: pld-scene"
      { [ -f build/release/build.ninja ] || $TS cmake --preset release > "$OUT/release-configure.log" 2>&1; } &&
      $TS cmake --build --preset release --target pld-scene -- -j$JOBS -l 48 > "$OUT/retake-build.log" 2>&1; echo "  rc $?" ;;
    scene-test)  # N1's tests, the self-check off then on
      gate; log "scene-test"
      (cd build/release && $TS ctest -R "pld_scene" -LE gpu -j$JOBS --output-on-failure) > "$OUT/scene-test.log" 2>&1
      grep -E "tests passed|tests failed|Total Test|\*\*\*Failed|Exception|Subprocess" "$OUT/scene-test.log" | head -20
      gate; log "scene-test, self-check on"
      (cd build/release && $TS env PALLADION_SELF_CHECK=1 ctest -R "pld_scene" -LE gpu -j$JOBS --output-on-failure) > "$OUT/scene-test-sc.log" 2>&1
      grep -E "tests passed|tests failed|Total Test|\*\*\*Failed|Exception|Subprocess" "$OUT/scene-test-sc.log" | head -20 ;;
    release)
      gate; log "release build"
      $TS cmake --preset release > "$OUT/release-configure.log" 2>&1 &&
      $TS cmake --build --preset release -- -j$JOBS -l 32 > "$OUT/release-build.log" 2>&1 || { log "release build failed"; return 1; }
      grep -c "warning:" "$OUT/release-build.log" | sed 's/^/  warning lines: /'
      gate; log "release ctest"
      (cd build/release && $TS env PALLADION_SELF_CHECK=1 ctest -R "pld_eval|pld_scene|graph" -LE gpu -j$JOBS --output-on-failure) > "$OUT/release-ctest.log" 2>&1
      grep -E "tests passed|tests failed|Total Test" "$OUT/release-ctest.log" ;;
    packages)
      log "packages: M3b's set, copied read-only"
      mkdir -p "$PK" && cp -n ../c12-n1-m3b/pk-m3b/*.pldn ../c12-n1-m3b/pk-m3b/cc/*.pldn "$PK"/ && ls "$PK" | wc -l ;;
    base)
      gate; log "base: M3b's pld-scene at 09983751b, in ../c12-n1-m3c-base"
      (cd ../c12-n1-m3c-base && git log --oneline -1 2>/dev/null; $TS cmake --preset release > "$OUT/base-configure.log" 2>&1 &&
        $TS cmake --build --preset release --target pld-scene -- -j$JOBS -l 32 > "$OUT/base-build.log" 2>&1); echo "  rc $?"
      ls -la ../c12-n1-m3c-base/build/release/bin/pld-scene ;;
    mini-build)
      # Resumable: a stop by pid loses nothing. Configure only where no build.ninja is (an interrupted
      # configure leaves none), and the builds are incremental: nothing is cleaned or removed.
      gate; log "mini: pld-scene and the sparse test here, pld-scene in the base"
      { [ -f build/release/build.ninja ] || $TS cmake --preset release > "$OUT/release-configure.log" 2>&1; } &&
      $TS cmake --build --preset release --target pld-scene pld_scene_sparse_test -- -j4 >> "$OUT/release-build.log" 2>&1; echo "  rc $?"
      (cd ../c12-n1-m3c-base && { [ -f build/release/build.ninja ] || cmake --preset release > "$OUT/base-configure.log" 2>&1; } &&
        cmake --build --preset release --target pld-scene -- -j4 >> "$OUT/base-build.log" 2>&1); echo "  base rc $?" ;;
    tilings)
      have=1; for t in vpan_715 vpan_7143 vzoom_715 vzoom_7143; do [ -s "$PK/glyph_tiling_$t.pldn" ] || have=0; done
      if [ $have = 1 ]; then log "tilings: the line's four already in the package directory: skipped"; ls "$PK"; return 0; fi
      gate; log "tilings: written by the sparse test at this head into the package directory"
      mkdir -p "$ROOT/.m3c/pk-new" "$PK" &&
      PLD_SPARSE_WRITE="$ROOT/.m3c/pk-new" build/release/cpp/scene/pld_scene_sparse_test --gtest_also_run_disabled_tests \
        --gtest_filter=SceneSparse.DISABLED_WriteSparsePackages > "$OUT/tilings.log" 2>&1; rc=$?; echo "  rc $rc"
      [ $rc = 0 ] || return 1
      for f in "$ROOT"/.m3c/pk-new/glyph_tiling_vpan_*.pldn "$ROOT"/.m3c/pk-new/glyph_tiling_vzoom_*.pldn; do  # whole files only
        cp "$f" "$PK/.$(basename "$f").part" && mv "$PK/.$(basename "$f").part" "$PK/$(basename "$f")"
      done; ls "$PK" ;;
    regimes)
      gate; log "regimes: the tilings written by the sparse test at this head"
      mkdir -p "$ROOT/.m3c/pk-new" &&
      PLD_SPARSE_WRITE="$ROOT/.m3c/pk-new" $TS build/release/cpp/scene/pld_scene_sparse_test --gtest_also_run_disabled_tests \
        --gtest_filter=SceneSparse.DISABLED_WriteSparsePackages > "$OUT/regimes.log" 2>&1; echo "  rc $?"
      for f in "$ROOT"/.m3c/pk-new/*.pldn; do b=$(basename "$f"); [ -f "$PK/$b" ] && { cmp -s "$f" "$PK/$b" && echo "  same bytes as M3b's: $b" || echo "  DIFFERENT from M3b's: $b"; }; done
      cp "$ROOT"/.m3c/pk-new/glyph_tiling_vzoom_cross_*.pldn "$ROOT"/.m3c/pk-new/glyph_tiling_vzoom_deep_*.pldn "$PK"/ ;;
    open)
      gate; log "open: D19's state per package"
      for p in "$PK"/*.pldn; do
        printf '%s ' "$(basename "$p" .pldn)"
        $TS build/release/bin/pld-scene open "$p" --frames 0:1 --steps 1 2>&1 | grep -o '"d19": {[^}]*}' || echo "open failed"
      done > "$OUT/open-d19.txt"; cat "$OUT/open-d19.txt" ;;
    cost)
      for m in vpan vzoom vzoom_cross vzoom_deep; do for n in 715 7143; do for s in 1 8; do for x in "" --no-stretch; do
        gate; log "cost $m $n $s $x"
        $TS build/release/bin/pld-scene cost "$PK/glyph_tiling_${m}_${n}.pldn" --steps $s $x > "$OUT/cost-$m-$n-s$s$x.json" 2>&1
        echo "  rc $?"
      done; done; done; done ;;
    allmodes)
      for p in "$PK"/*.pldn; do
        b=$(basename "$p" .pldn)
        gate; log "all-modes $b"
        if [ "$b" = w_math ]; then
          $TS env PALLADION_SELF_CHECK=1 build/release/bin/pld-scene verify "$p" --all-modes --frames 0:240 > "$OUT/allmodes-$b-sc.txt" 2>&1; echo "  rc $? (frames 0-239, self-check on)"
          $TS env PALLADION_SELF_CHECK=0 build/release/bin/pld-scene verify "$p" --all-modes > "$OUT/allmodes-$b.txt" 2>&1; echo "  rc $? (every frame, self-check off)"
        else
          $TS env PALLADION_SELF_CHECK=1 build/release/bin/pld-scene verify "$p" --all-modes > "$OUT/allmodes-$b.txt" 2>&1; echo "  rc $?"
        fi
      done ;;
    sanitize)
      gate; log "sanitize build"
      $TS cmake --preset sanitize > "$OUT/sanitize-configure.log" 2>&1 &&
      $TS cmake --build --preset sanitize -- -j$JOBS -l 32 > "$OUT/sanitize-build.log" 2>&1 || { log "sanitize build failed"; return 1; }
      gate; log "sanitize ctest"
      (cd build/sanitize && $TS ctest -R "pld_eval|pld_scene|graph" -LE gpu -j$JOBS --output-on-failure) > "$OUT/sanitize-ctest.log" 2>&1
      grep -E "tests passed|tests failed|Total Test" "$OUT/sanitize-ctest.log" ;;
    tsan)
      gate; log "tsan build"
      [ -f build/tsan/build.ninja ] || $TS cmake -S . -B build/tsan -G Ninja --toolchain cmake/toolchain.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DPALLADION_SANITIZE=OFF -DCMAKE_CXX_FLAGS='-fsanitize=thread -g' -DCMAKE_C_FLAGS='-fsanitize=thread -g' \
        -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread -DCMAKE_SHARED_LINKER_FLAGS=-fsanitize=thread > "$OUT/tsan-configure.log" 2>&1
      $TS cmake --build build/tsan --target pld_scene_corpus_test -- -j$JOBS -l 32 > "$OUT/tsan-build.log" 2>&1 || { log "tsan build failed"; return 1; }
      gate; log "tsan run"
      $TS env PALLADION_SELF_CHECK=1 TSAN_OPTIONS="halt_on_error=1 second_deadlock_stack=1" \
        build/tsan/cpp/scene/pld_scene_corpus_test --gtest_filter='SceneGenerators.*:SceneCarry.WorkersTakeTheirFirstFrameAtOnce*:SceneCarry.WorkersRealizeADeepRun*' > "$OUT/tsan.log" 2>&1
      echo "  rc $?"; grep -E "PASSED|FAILED|WARNING: ThreadSanitizer" "$OUT/tsan.log" | sort | uniq -c ;;
  esac
}
# The run's pid (a stop is by it: `kill -- -PID` ends its session, which setsid made, and nothing
# else), its start, and a flag 15 minutes in while it still runs; the watcher is stopped at the end.
case "$1" in mini-build) PIDFILE=$ROOT/.m3c/mini-prep.pid ;; *) PIDFILE=$ROOT/.m3c/chain.pid ;; esac
echo $$ > "$PIDFILE"
log "chain start: $* (pid $$)"
( trap 'kill $SP 2>/dev/null; exit 0' TERM; sleep 900 & SP=$!; wait $SP; log "chain: still running 15 minutes in: $*" ) &
WATCH=$!
for s in "$@"; do step "$s"; done
kill "$WATCH" 2>/dev/null
log "chain done: $*"
touch "$OUT/done-$(echo "$*" | tr ' ' '-')"
