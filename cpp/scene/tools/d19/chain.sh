#!/bin/bash
# D19's (C12 N1 M3c) untimed chain: on palladion-cpu under the standing arrangement (16 CPUs by
# taskset, nice 10 from the launch, own runtime directory, the load and disk gate before every step,
# each printing its line), and the mini's preparation for the measured line. Data, packages and
# logs go under the checkout's .m3c/ (not tracked); M3C_OUT names the output directory.
# Usage, inside tools/env, launched detached through tools/on --no-sync:
#   bash cpp/scene/tools/d19/detach.sh .m3c/chainN.log nice -n 10 bash cpp/scene/tools/d19/chain.sh <step>...
# Steps: base (the retake's baseline pld-scene in ../c12-n1-m3c-base, at BASE_HEAD: main once the
# twenty-ninth landing carries C3's stroke view and A2, else a8019fb94, b7a578a14 with A2), release,
# packages (N1's set rebuilt at this head into $PK), c3-packages (C3's four cut plots by the tree's
# perf/workloads/cut_plots generator, or the one $C3_CUT_PLOTS names, and create_plot_sampled, into $PK), regimes, open, cost, allmodes,
# sanitize, tsan;
# mini-build and tilings on the mini.
# A step whose build fails stops the chain (exit 2), as everything after it may read its binaries; a
# step whose tests or rows fail is recorded and the chain goes on, exiting 1 at its end. Every binary a
# step runs is built by that step (incremental), printed with the checkout's head and its build time.
set -u
cd "$(dirname "$0")/../../../.."
ROOT=$PWD
OUT=${M3C_OUT:-$ROOT/.m3c/out}; case $OUT in /*) ;; *) OUT=$ROOT/$OUT ;; esac; mkdir -p "$OUT"
# Each invocation its own runtime directory, so the daemon its package builds start is its own alone
# (two chains of one checkout never share one) and is stopped at its exit (cancel_jobs).
mkdir -p "$ROOT/.m3c" && PALLADION_RUNTIME_DIR=$(mktemp -d "$ROOT/.m3c/runtime.XXXXXX") || { echo "chain: no runtime directory" >&2; exit 2; }
export PALLADION_RUNTIME_DIR
PK=${M3C_PK:-$ROOT/.m3c/pk}  # the packages: the packages step writes them, the rest read them
# Absolute, as OUT: a package built through palladion's Runner (path_reveal) is written relative to
# the Runner's project directory (the package directory itself), not this checkout.
case $PK in /*) ;; *) PK=$ROOT/$PK ;; esac
# A package directory named by M3C_PK must exist (a step reading it never falls back to another),
# unless the chain's packages step makes it.
case " $* " in
  *" packages "*) ;;
  *) [ -z "${M3C_PK:-}" ] || [ -d "$M3C_PK" ] || { echo "chain: M3C_PK names no directory: $M3C_PK" >&2; exit 2; } ;;
esac
JOBS=${M3C_JOBS:-16}  # build jobs (a host shared with others sets fewer)
if [ "$(uname -s)" = Darwin ]; then  # the mini: no taskset; its gate is the line's (load below 4)
  TS=""; LIMIT=${M3C_LOAD_LIMIT:-4}
  load_now() { sysctl -n vm.loadavg | awk '{print $2}'; }
  free_now() { df -g "$ROOT" | tail -1 | awk '{print $4}'; }
else
  TS="taskset -c 0-15"; LIMIT=${M3C_LOAD_LIMIT:-32}
  [ "$(nproc)" -lt 16 ] && TS=""
  load_now() { cut -d' ' -f1 /proc/loadavg; }
  free_now() { df -BG --output=avail "$ROOT" | tail -1 | tr -dc 0-9; }
fi
log() { echo "[$(date -u +%H:%M:%SZ)] $*"; }
# The checkout's head: its commit where it is a git checkout (and whether it is dirty), else what
# tools/on synced; with a digest of its cpp/ sources, which a reader compares with the head's.
SHA=sha256sum; command -v sha256sum > /dev/null || SHA="shasum -a 256"
head_of() {
  local d=${1:-.}
  ( cd "$d" || exit
    if git rev-parse HEAD > /dev/null 2>&1; then
      echo "$(git rev-parse --short=12 HEAD)$( [ -n "$(git status --short -uno)" ] && echo ' (dirty)'), cpp digest $(git ls-files cpp | LC_ALL=C sort | xargs $SHA | $SHA | cut -c1-16)"
    else
      echo "synced at $(cat .pld-sync-commit 2>/dev/null || echo unknown), cpp digest $(grep '^cpp/' .pld-sync-manifest | LC_ALL=C sort | xargs $SHA | $SHA | cut -c1-16)"
    fi )
}
stamp() { echo "  $1: built $(date -u -r "$1" +%Y-%m-%dT%H:%M:%SZ)"; }
# build <log> <targets...>: the release targets, incremental (the first run configures); 2 on failure.
build() {
  local out=$1; shift
  log "build at $(head_of): $*"
  { [ -f build/release/build.ninja ] || $TS cmake --preset release > "$OUT/release-configure.log" 2>&1; } &&
  $TS cmake --build --preset release --target "$@" -- -j$JOBS -l 48 > "$OUT/$out" 2>&1
  local rc=$?; echo "  rc $rc"; grep -c "warning:" "$OUT/$out" | sed 's/^/  warning lines: /'
  [ $rc = 0 ] || { grep -E "error:|FAILED" "$OUT/$out" | head -30; return 2; }
}
# The retake's baseline: ../c12-n1-m3c-base at this commit (C3's stroke view and A2 without the levers,
# both merged into the levers; main's head after the twenty-ninth landing is given as M3C_BASE_HEAD, its
# first twelve hex digits), its head checked by retake-prep.
BASE_HEAD=${M3C_BASE_HEAD:-a8019fb94}
FAILED=0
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
TARGETS=${M3C_TARGETS:-pld_scene_test pld_scene_key_contract_test pld_scene_corpus_test pld_scene_sparse_test pld_scene_tool_test pld_scene_math_census_test pld-scene}
P=build/release/bin/pld-scene; SPARSE=build/release/cpp/scene/pld_scene_sparse_test
# ctest_in <dir> <log> <args...>: ctest's status kept, its summary printed; 1 when a test failed.
ctest_in() {
  local dir=$1 out=$2; shift 2
  (cd "$dir" && $TS "$@" --output-on-failure) > "$OUT/$out" 2>&1
  local rc=$?
  grep -E "tests passed|tests failed|Total Test|\*\*\*Failed|Exception|Subprocess" "$OUT/$out" | head -20
  echo "  ctest rc $rc"; [ $rc = 0 ] || return 1
}
# d19_state <package>: its D19 state as pld-scene open prints it; 1 when open fails or prints none.
d19_state() {
  local out rc st
  out=$($TS $P open "$1" --frames 0:1 --steps 1 2>&1); rc=$?
  st=$(printf '%s\n' "$out" | grep -o '"d19": {[^}]*}')
  if [ $rc != 0 ] || [ -z "$st" ]; then echo "open failed (rc $rc)"; return 1; fi
  echo "$st"
}
step() {
  case "$1" in
    scene-build)  # N1's targets only, incremental (the first run configures)
      gate; build scene-build.log $TARGETS || return 2
      local t
      for t in $TARGETS; do  # each requested output (pld-scene in bin/, the tests under cpp/scene/)
        if [ "$t" = pld-scene ]; then stamp $P; elif [ -x "build/release/cpp/scene/$t" ]; then stamp "build/release/cpp/scene/$t"; fi
      done
      return 0 ;;
    retake-prep)  # before the retake, untimed: every package the retake reads present in its directory
      # and hashed (compared by hand with the build hosts' and the MacBook's). The retake builds its binaries.
      local pk=$PK missing=0 n
      log "retake-prep: packages in $pk"
      [ -d "$pk" ] || { log "retake-prep: no directory $pk"; return 1; }
      for n in glyph_tiling_vzoom_cross_715 glyph_tiling_vzoom_cross_7143 glyph_tiling_vzoom_deep_715 glyph_tiling_vzoom_deep_7143 \
               glyph_tiling_vpan_715 glyph_tiling_vpan_7143 glyph_tiling_vzoom_715 glyph_tiling_vzoom_7143 \
               glyph_tiling_root_rank_715 glyph_tiling_root_rank_7143 cost_plotscut_pan cost_plotsxcut_pan \
               create_plot_sampled w_math; do
        [ -s "$pk/$n.pldn" ] || { echo "  MISSING: $pk/$n.pldn"; missing=1; }
      done
      (cd "$pk" && $SHA *.pldn) > "$OUT/retake-pk-sha256.txt" || { log "retake-prep: hashing failed"; return 1; }
      echo "  $(wc -l < "$OUT/retake-pk-sha256.txt") packages hashed"
      # The baseline: ../c12-n1-m3c-base at $BASE_HEAD and clean (a git checkout) or synced from it, its
      # pld-scene built (the base step) and printed with its head and build time.
      local bh; bh=$(head_of ../c12-n1-m3c-base); log "retake-prep: base at $bh"
      case "$bh" in
        "$BASE_HEAD"*"(dirty)"*) log "retake-prep: the base is dirty"; return 1 ;;
        "$BASE_HEAD"* | "synced at $BASE_HEAD"*) ;;
        *) log "retake-prep: the base is not at $BASE_HEAD"; return 1 ;;
      esac
      step base || return $?
      [ $missing = 0 ] || return 1 ;;
    scene-test)  # N1's tests, the self-check off then on (scene-build first: it builds what they run)
      local bad=0
      gate; log "scene-test"
      ctest_in build/release scene-test.log ctest -R "pld_scene" -LE gpu -j$JOBS || bad=1
      gate; log "scene-test, self-check on"
      ctest_in build/release scene-test-sc.log env PALLADION_SELF_CHECK=1 ctest -R "pld_scene" -LE gpu -j$JOBS || bad=1
      return $bad ;;
    release)
      gate; log "release build at $(head_of)"
      $TS cmake --preset release > "$OUT/release-configure.log" 2>&1 &&
      $TS cmake --build --preset release -- -j$JOBS -l 32 > "$OUT/release-build.log" 2>&1 || { log "release build failed"; return 2; }
      grep -c "warning:" "$OUT/release-build.log" | sed 's/^/  warning lines: /'; stamp $P
      gate; log "release ctest"
      ctest_in build/release release-ctest.log env PALLADION_SELF_CHECK=1 ctest -R "pld_eval|pld_scene|graph" -LE gpu -j$JOBS ;;
    packages)  # N1's package set rebuilt at this head into $PK (C3's cut plots apart: they come from C3)
      gate; build packages-build.log pld_eval_paths_test pld_scene_sparse_test pld_scene_corpus_test pld-ir palladiond palladion || return 2
      local B=build/release n bad=0 d flags b
      for b in $B/cpp/eval/pld_eval_paths_test $SPARSE $B/cpp/scene/pld_scene_corpus_test $B/cpp/ir/pld-ir $B/bin/palladiond; do stamp "$b"; done
      mkdir -p "$PK" "$ROOT/.m3c/pk-new" || return 1
      log "packages: the tilings, the sparse and view-group tilings, the trails"
      PLD_GLYPH_WRITE="$PK" $TS $B/cpp/eval/pld_eval_paths_test --gtest_also_run_disabled_tests \
        --gtest_filter=GlyphTiling.DISABLED_WritePackages > "$OUT/packages-glyph.log" 2>&1 || { log "  glyph tilings failed"; bad=1; }
      PLD_SPARSE_WRITE="$ROOT/.m3c/pk-new" $TS $SPARSE --gtest_also_run_disabled_tests \
        --gtest_filter=SceneSparse.DISABLED_WriteSparsePackages > "$OUT/packages-sparse.log" 2>&1 &&
        cp "$ROOT"/.m3c/pk-new/*.pldn "$PK"/ || { log "  sparse tilings failed"; bad=1; }
      PLD_TRAIL_WRITE="$PK" $TS $B/cpp/scene/pld_scene_corpus_test --gtest_also_run_disabled_tests \
        --gtest_filter=SceneCorpus.DISABLED_WriteTrailPackages > "$OUT/packages-trails.log" 2>&1 || { log "  trails failed"; bad=1; }
      log "packages: static_paths, w_math, read_leaf"
      { python3 perf/workloads/static_paths/static_paths.py "$PK" 10000 &&
        $B/cpp/ir/pld-ir build "$PK/static_paths.wire" -o "$PK/static_paths.pldn"; } > "$OUT/packages-static.log" 2>&1 || { log "  static_paths failed"; bad=1; }
      { python3 -c "import sys; sys.path.insert(0, 'cpp/ir/tests/py'); import bench_builder; bench_builder.scene().write_wire('$PK/w_math.wire')" &&
        $B/cpp/ir/pld-ir build "$PK/w_math.wire" -o "$PK/w_math.pldn"; } > "$OUT/packages-wmath.log" 2>&1 || { log "  w_math failed"; bad=1; }
      { python3 perf/workloads/read_leaf/leaf.py "$PK" 200 &&
        $B/cpp/ir/pld-ir build "$PK/leaf-time.wire" -o "$PK/leaf-time.pldn" &&
        $B/cpp/ir/pld-ir build "$PK/leaf-read.wire" -o "$PK/leaf-read.pldn"; } > "$OUT/packages-leaf.log" 2>&1 || { log "  read_leaf failed"; bad=1; }
      log "packages: the supported examples, through their scripts"
      while read -r d flags; do
        [ -n "$d" ] || continue
        flags=${flags%%#*}
        python3 examples/$d/scene.py --build $flags --out "$PK/ex-$d" > "$OUT/packages-ex-$d.log" 2>&1 &&
          cp "$PK/ex-$d/scene.pldn" "$PK/$d.pldn" || { log "  example $d failed"; bad=1; }
      done < <(grep -v '^#' examples/SUPPORTED)
      find "$PK" -maxdepth 1 -name '*.wire' -delete
      n=$(ls "$PK"/*.pldn 2>/dev/null | wc -l | tr -d ' ')
      (cd "$PK" && $SHA *.pldn) > "$OUT/packages-sha256.txt" || bad=1; cat "$OUT/packages-sha256.txt"
      log "packages: $n in $PK"
      return $bad ;;
    c3-packages)  # C3's four cut plots, by the tree's generator (or the one $C3_CUT_PLOTS names, checked
      # against $C3_CUT_PLOTS_SHA256 when that is set), and create_plot_sampled from the tree's path_reveal
      # workload, into $PK
      local gen=${C3_CUT_PLOTS:-$ROOT/perf/workloads/cut_plots/cost_plots_scene.py} want=${C3_CUT_PLOTS_SHA256:-} sum bad=0 m v f
      [ -f "$gen" ] || { log "c3-packages: no generator at $gen"; return 1; }
      sum=$($SHA "$gen" | cut -d' ' -f1)
      log "c3-packages: the cut-plot generator $gen, sha256 $sum"
      case "$sum" in "$want"*) ;; *) log "c3-packages: its sha256 does not begin $want: stopping the step"; return 1 ;; esac
      gate; build c3-build.log pld-ir palladiond palladion || return 2
      stamp build/release/cpp/ir/pld-ir; stamp build/release/bin/palladiond
      mkdir -p "$PK" || return 1
      for v in still pan; do for m in plotscut plotsxcut; do
        rm -f "$PK/cost_${m}_${v}.wire" "$PK/cost_${m}_${v}.pldn"
        { python3 "$gen" "$PK" $v $m && build/release/cpp/ir/pld-ir build "$PK/cost_${m}_${v}.wire" -o "$PK/cost_${m}_${v}.pldn"; } \
          > "$OUT/c3-$m-$v.log" 2>&1 || { log "  FAIL $m $v"; bad=1; }
      done; done
      rm -f "$PK/create_plot_sampled.pldn"
      python3 perf/workloads/path_reveal/path_reveal.py "$PK" create_plot_sampled --package build/release/cpp/ir/pld-ir \
        > "$OUT/c3-create_plot_sampled.log" 2>&1 || { log "  FAIL create_plot_sampled"; bad=1; }
      find "$PK" -maxdepth 1 -name 'cost_plots*.wire' -delete
      for f in cost_plotscut_still cost_plotscut_pan cost_plotsxcut_still cost_plotsxcut_pan create_plot_sampled; do
        if [ -s "$PK/$f.pldn" ]; then echo "  $(cd "$PK" && $SHA "$f.pldn")"; else log "  missing or empty: $f.pldn"; bad=1; fi
      done
      return $bad ;;
    base)
      gate; log "base: the baseline's pld-scene, in ../c12-n1-m3c-base"
      log "base at $(head_of ../c12-n1-m3c-base)"
      (cd ../c12-n1-m3c-base && $TS cmake --preset release > "$OUT/base-configure.log" 2>&1 &&
        $TS cmake --build --preset release --target pld-scene -- -j$JOBS -l 32 > "$OUT/base-build.log" 2>&1)
      local rc=$?; echo "  rc $rc"; [ $rc = 0 ] || return 2
      stamp ../c12-n1-m3c-base/build/release/bin/pld-scene ;;
    mini-build)
      # Resumable: a stop by pid loses nothing. Configure only where no build.ninja is (an interrupted
      # configure leaves none), and the builds are incremental: nothing is cleaned or removed.
      gate; log "mini: pld-scene and the sparse test here, pld-scene in the base"
      { [ -f build/release/build.ninja ] || $TS cmake --preset release > "$OUT/release-configure.log" 2>&1; } &&
      $TS cmake --build --preset release --target pld-scene pld_scene_sparse_test -- -j4 >> "$OUT/release-build.log" 2>&1
      local rc=$?; echo "  rc $rc at $(head_of)"; [ $rc = 0 ] || return 2; stamp $P
      (cd ../c12-n1-m3c-base && { [ -f build/release/build.ninja ] || cmake --preset release > "$OUT/base-configure.log" 2>&1; } &&
        cmake --build --preset release --target pld-scene -- -j4 >> "$OUT/base-build.log" 2>&1)
      rc=$?; echo "  base rc $rc at $(head_of ../c12-n1-m3c-base)"; [ $rc = 0 ] || return 2
      stamp ../c12-n1-m3c-base/build/release/bin/pld-scene ;;
    tilings)
      have=1; for t in vpan_715 vpan_7143 vzoom_715 vzoom_7143; do [ -s "$PK/glyph_tiling_$t.pldn" ] || have=0; done
      if [ $have = 1 ]; then log "tilings: the line's four already in the package directory: skipped"; ls "$PK"; return 0; fi
      gate; build tilings-build.log pld_scene_sparse_test || return 2; stamp $SPARSE
      log "tilings: written by the sparse test at this head into the package directory"
      mkdir -p "$ROOT/.m3c/pk-new" "$PK" &&
      PLD_SPARSE_WRITE="$ROOT/.m3c/pk-new" build/release/cpp/scene/pld_scene_sparse_test --gtest_also_run_disabled_tests \
        --gtest_filter=SceneSparse.DISABLED_WriteSparsePackages > "$OUT/tilings.log" 2>&1; rc=$?; echo "  rc $rc"
      [ $rc = 0 ] || return 1
      for f in "$ROOT"/.m3c/pk-new/glyph_tiling_vpan_*.pldn "$ROOT"/.m3c/pk-new/glyph_tiling_vzoom_*.pldn; do  # whole files only
        cp "$f" "$PK/.$(basename "$f").part" && mv "$PK/.$(basename "$f").part" "$PK/$(basename "$f")"
      done; ls "$PK" ;;
    regimes)
      gate; build regimes-build.log pld_scene_sparse_test || return 2; stamp $SPARSE
      log "regimes: the tilings written by the sparse test at this head"
      mkdir -p "$ROOT/.m3c/pk-new" &&
      PLD_SPARSE_WRITE="$ROOT/.m3c/pk-new" $TS $SPARSE --gtest_also_run_disabled_tests \
        --gtest_filter=SceneSparse.DISABLED_WriteSparsePackages > "$OUT/regimes.log" 2>&1
      local rc=$?; echo "  rc $rc"; [ $rc = 0 ] || return 1
      for f in "$ROOT"/.m3c/pk-new/*.pldn; do b=$(basename "$f"); [ -f "$PK/$b" ] && { cmp -s "$f" "$PK/$b" && echo "  same bytes as the package directory's: $b" || echo "  DIFFERENT from the package directory's: $b"; }; done
      cp "$ROOT"/.m3c/pk-new/glyph_tiling_vzoom_cross_*.pldn "$ROOT"/.m3c/pk-new/glyph_tiling_vzoom_deep_*.pldn "$PK"/ || return 1 ;;
    open)
      gate; build open-build.log pld-scene || return 2; stamp $P
      log "open: D19's state per package"
      local bad=0 n=0 p st
      : > "$OUT/open-d19.txt"
      for p in "$PK"/*.pldn; do
        [ -f "$p" ] || continue
        n=$((n + 1))
        st=$(d19_state "$p") || bad=1
        echo "$(basename "$p" .pldn) $st" >> "$OUT/open-d19.txt"
      done
      cat "$OUT/open-d19.txt"
      [ $n -gt 0 ] || { log "open: no packages in $PK"; return 1; }
      return $bad ;;
    cost)
      gate; build cost-build.log pld-scene || return 2; stamp $P
      local bad=0
      for m in vpan vzoom vzoom_cross vzoom_deep; do for n in 715 7143; do for s in 1 8; do for x in "" --no-stretch; do
        gate; log "cost $m $n $s $x"
        $TS $P cost "$PK/glyph_tiling_${m}_${n}.pldn" --steps $s $x > "$OUT/cost-$m-$n-s$s$x.json" 2>&1
        rc=$?; echo "  rc $rc"; [ $rc = 0 ] || bad=1
      done; done; done; done
      return $bad ;;
    allmodes)  # every package of $PK in every mode, D19's state printed per package first (pld-scene open)
      gate; build allmodes-build.log pld-scene || return 2; stamp $P
      local bad=0 n=0 d p b st found names=" "
      local -a dirs=("$PK") list=()
      for d in "${dirs[@]}"; do  # each directory must hold packages: none read is a failure, not a pass
        found=0
        for p in "$d"/*.pldn; do
          [ -f "$p" ] || continue
          found=1; b=$(basename "$p")
          case "$names" in *" $b "*) continue ;; esac  # each package once by name, the first directory's
          names="$names$b "; list+=("$p")
        done
        [ $found = 1 ] || { log "all-modes: no packages in $d"; return 1; }
      done
      log "all-modes over ${dirs[*]}: ${#list[@]} packages"
      # Packages at a time: .m3c/allmodes-par's number, read before each start (so a run is slowed or
      # widened by writing it), else M3C_ALLMODES_PAR, else 4. Each runs in a job of this shell whose
      # status is kept in its own file; every one is waited for, and a missing status is a failure.
      local par=${M3C_ALLMODES_PAR:-4} parfile=$ROOT/.m3c/allmodes-par was="" want running
      local -a pids=()
      rm -f "$OUT"/allmodes-*.rc
      for p in "${list[@]}"; do
        b=$(basename "$p" .pldn); n=$((n + 1))
        while :; do  # this step's verifies still running
          want=$(tr -dc 0-9 < "$parfile" 2>/dev/null); [ -n "$want" ] && [ "$want" -gt 0 ] && par=$want
          [ "$par" != "$was" ] && { log "all-modes: $par at a time"; was=$par; }
          running=0
          for j in "${pids[@]}"; do kill -0 "$j" 2>/dev/null && running=$((running + 1)); done
          [ $running -lt "$par" ] && break; sleep 5
        done
        gate; st=$(d19_state "$p") || bad=1; log "all-modes $b: $st"
        ( if [ "$b" = w_math ]; then
            $TS env PALLADION_SELF_CHECK=1 $P verify "$p" --all-modes --frames 0:240 > "$OUT/allmodes-$b-sc.txt" 2>&1; r1=$?
            $TS env PALLADION_SELF_CHECK=0 $P verify "$p" --all-modes > "$OUT/allmodes-$b.txt" 2>&1; r2=$?
            log "  $b: rc $r1 (frames 0-239, self-check on), rc $r2 (every frame, self-check off)"
            [ $r1 = 0 ] && [ $r2 = 0 ]; echo $? > "$OUT/allmodes-$b.rc"
          else
            $TS env PALLADION_SELF_CHECK=1 $P verify "$p" --all-modes > "$OUT/allmodes-$b.txt" 2>&1; r1=$?
            log "  $b: rc $r1"; echo $r1 > "$OUT/allmodes-$b.rc"
          fi ) &
        pids+=($!)
      done
      wait "${pids[@]}"
      for p in "${list[@]}"; do
        b=$(basename "$p" .pldn)
        [ "$(cat "$OUT/allmodes-$b.rc" 2>/dev/null)" = 0 ] || { log "all-modes $b: failed or no status"; bad=1; }
      done
      log "all-modes: $n packages"; stamp $P
      [ $n -gt 0 ] || return 1
      return $bad ;;
    sanitize)
      gate; log "sanitize build at $(head_of)"
      $TS cmake --preset sanitize > "$OUT/sanitize-configure.log" 2>&1 &&
      $TS cmake --build --preset sanitize -- -j$JOBS -l 32 > "$OUT/sanitize-build.log" 2>&1 || { log "sanitize build failed"; return 2; }
      stamp build/sanitize/cpp/scene/pld_scene_corpus_test
      gate; log "sanitize ctest"
      ctest_in build/sanitize sanitize-ctest.log ctest -R "pld_eval|pld_scene|graph" -LE gpu -j$JOBS ;;
    tsan)
      gate; log "tsan build at $(head_of)"
      [ -f build/tsan/build.ninja ] || $TS cmake -S . -B build/tsan -G Ninja --toolchain cmake/toolchain.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DPALLADION_SANITIZE=OFF -DCMAKE_CXX_FLAGS='-fsanitize=thread -g' -DCMAKE_C_FLAGS='-fsanitize=thread -g' \
        -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread -DCMAKE_SHARED_LINKER_FLAGS=-fsanitize=thread > "$OUT/tsan-configure.log" 2>&1
      $TS cmake --build build/tsan --target pld_scene_corpus_test -- -j$JOBS -l 32 > "$OUT/tsan-build.log" 2>&1 || { log "tsan build failed"; return 2; }
      stamp build/tsan/cpp/scene/pld_scene_corpus_test
      gate; log "tsan run"
      $TS env PALLADION_SELF_CHECK=1 TSAN_OPTIONS="halt_on_error=1 second_deadlock_stack=1" \
        build/tsan/cpp/scene/pld_scene_corpus_test --gtest_filter='SceneGenerators.*:SceneCarry.WorkersTakeTheirFirstFrameAtOnce*:SceneCarry.WorkersRealizeADeepRun*' > "$OUT/tsan.log" 2>&1
      local rc=$?; echo "  rc $rc"; grep -E "PASSED|FAILED|WARNING: ThreadSanitizer" "$OUT/tsan.log" | sort | uniq -c
      [ $rc = 0 ] || return 1 ;;
  esac
}
# The run's pid (a stop is by it: `kill -- -PID` ends its session, which setsid made, and nothing
# else), its start, and a flag 15 minutes in while it still runs. At exit, however it comes (a gate's
# exit 3 included), the watcher is cancelled only while it is still a running job of this shell, and
# waited for: no signal goes to a pid that may since have been reused.
case "$1" in mini-build) PIDFILE=$ROOT/.m3c/mini-prep.pid ;; *) PIDFILE=$ROOT/.m3c/chain.pid ;; esac
echo $$ > "$PIDFILE"
log "chain start: $* (pid $$) at $(head_of)"
WATCH=
cancel_watch() {
  if [ -n "$WATCH" ] && jobs -pr | grep -qx "$WATCH"; then kill "$WATCH" 2>/dev/null; fi
  [ -n "$WATCH" ] && wait "$WATCH" 2>/dev/null
  WATCH=
}
# At exit, every job of this shell still running (the watcher; all-modes' verifies after a gate's exit 3)
# is cancelled and waited for; none is signalled once it has ended. The palladiond a package build
# started lives in this chain's own runtime directory (no other session's), so it is stopped here too.
cancel_jobs() {
  local j
  for j in $(jobs -pr); do kill "$j" 2>/dev/null; done
  wait 2>/dev/null
  WATCH=
  stop_daemon
}
stop_daemon() {
  if [ -n "$(ls -A "$PALLADION_RUNTIME_DIR" 2>/dev/null)" ]; then
    { [ -x build/release/bin/palladion ] && build/release/bin/palladion daemon stop > /dev/null 2>&1; } ||
      { log "chain: palladion daemon stop failed in $PALLADION_RUNTIME_DIR (kept)"; return 0; }
  fi
  rm -rf "$PALLADION_RUNTIME_DIR"
}
trap cancel_jobs EXIT
( trap 'for j in $(jobs -pr); do kill "$j" 2>/dev/null; done; exit 0' TERM
  sleep "${M3C_WATCH_SECONDS:-900}" & wait $!
  log "chain: still running $(( ${M3C_WATCH_SECONDS:-900} / 60 )) minutes in: $*" ) &
WATCH=$!
for s in "$@"; do
  step "$s"; rc=$?
  if [ $rc = 2 ]; then log "chain: $s's build failed: stopping"; exit 2; fi
  [ $rc = 0 ] || { log "chain: $s failed (rc $rc)"; FAILED=1; }
done
cancel_watch
if [ $FAILED = 0 ]; then log "chain done: $*"; else log "chain done with failures: $*"; fi
touch "$OUT/done-$(echo "$*" | tr ' ' '-')"
exit $FAILED
