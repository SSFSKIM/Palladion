#!/bin/bash
# N1's M4 (C12): the timed batch's preparation, untimed, from the checkout root inside tools/env, on the host that
# will run the batch (palladion-cpu or the mini; palladion-eng1 for the rehearsal). Steps, in the order given:
#   build     the release targets the batch and its packages use (pld-scene, pld-ir, palladiond, palladion, the
#             glyph tilings' writer, pld_scene_test and pld_scene_tool_test)
#   bytecode  the SDK's bytecode written (issue #293): nothing the batch times starts Python, and the packages
#             step's builds start from compiled modules
#   packages  the batch's packages into $M4_PK (.m4/pk): the examples of examples/SUPPORTED by their scripts,
#             spike C's morph and camera scenes (cpp/scene/perf/), W-math, static_paths at 10^4, the glyph
#             tilings at 715 and 7,143 glyphs, and foundation_seams' read-driven plot with its base
#             (cpp/scene/perf/plot_edit.py); each package's sha256 in $M4_PK/SHA256
#   shuffle   Linux: 12 lld links of pld-scene, -ffunction-sections, --shuffle-sections=.text*=<seed>
#             (shuffle.sh), into build/shuffle/seeds/s<seed>/pld-scene; M4_LINK_SEEDS="1 2 3" builds only those
#   orderfile macOS: the seeded order-file links that cpp/scene/tools/m4/mini_links names (orderfile.sh link), or
#             nothing when it names the release link
# Every step's binaries printed with the checkout's commit and their build time. The done-marker .m4/prep/done
# holds "<step> <rc>" per step; the script exits non-zero when any step failed. Builds pass ninja the host's load
# limit (PALLADION_BUILD_LOAD). A daemon the packages step starts has this run's own runtime directory and is
# stopped by it.
set -u
cd "$(dirname "$0")/../../../.." || exit 1
ROOT=$PWD
O=$ROOT/.m4/prep; mkdir -p "$O"; rm -f "$O/done" "$O/done.tmp"
PK=${M4_PK:-$ROOT/.m4/pk}; case $PK in /*) ;; *) PK=$ROOT/$PK ;; esac
mkdir -p "$ROOT/.m4" && PALLADION_RUNTIME_DIR=$(mktemp -d "$ROOT/.m4/runtime-prep.XXXXXX") || exit 2
chmod 700 "$PALLADION_RUNTIME_DIR"; export PALLADION_RUNTIME_DIR
L=(); [ -n "${PALLADION_BUILD_LOAD:-}" ] && L=(-- -l "$PALLADION_BUILD_LOAD")
SHA=sha256sum; command -v sha256sum > /dev/null || SHA="shasum -a 256"
log() { echo "[$(date -u +%H:%M:%SZ)] $*"; }
mtime() { if [ "$(uname -s)" = Darwin ]; then date -u -r "$(stat -f %m "$1")" +%FT%TZ; else date -u -r "$1" +%FT%TZ; fi; }
stamp() { echo "  $1: built $(mtime "$1") sha256 $($SHA "$1" | cut -c1-16)"; }
B=build/release
log "prep at $(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD 2>/dev/null): $*"
stop_daemon() { [ -x $B/bin/palladion ] && $B/bin/palladion daemon stop > /dev/null 2>&1; true; }
trap stop_daemon EXIT
step() {
  case "$1" in
    build)
      { [ -f $B/build.ninja ] || cmake --preset release > "$O/configure.log" 2>&1; } &&
        cmake --build --preset release --target pld-scene pld-ir palladiond palladion pld_eval_paths_test \
          pld_scene_test pld_scene_tool_test ${L[@]+"${L[@]}"} > "$O/build.log" 2>&1
      local rc=$?; tail -1 "$O/build.log"; [ $rc = 0 ] || { grep -E "error:|FAILED" "$O/build.log" | head -20; return 2; }
      for b in $B/bin/pld-scene $B/cpp/ir/pld-ir $B/bin/palladiond $B/bin/palladion $B/cpp/eval/pld_eval_paths_test; do
        stamp $b; done ;;
    bytecode)
      local sdk="python/palladion python/palladion_materializer/src"
      # shellcheck disable=SC2086
      env -u PYTHONDONTWRITEBYTECODE python3 -m compileall -q $sdk > /dev/null || return 1
      # shellcheck disable=SC2086
      echo "  bytecode: $(find $sdk -name '*.pyc' | wc -l | tr -d ' ') files for $(find $sdk -name '*.py' | wc -l | tr -d ' ') sources" ;;
    packages)
      local bad=0 d flags n
      mkdir -p "$PK" && rm -f "${PK:?}"/*.pldn "${PK:?}"/*.wire
      log "packages: the glyph tilings"
      PLD_GLYPH_WRITE="$PK" $B/cpp/eval/pld_eval_paths_test --gtest_also_run_disabled_tests \
        --gtest_filter=GlyphTiling.DISABLED_WritePackages > "$O/packages-glyph.log" 2>&1 || { log "  glyph tilings failed"; bad=1; }
      rm -f "${PK:?}"/glyph_tiling_*_whole.pldn  # the batch reads the glyph form only
      log "packages: static_paths, w_math, camera_grid"
      { python3 perf/workloads/static_paths/static_paths.py "$PK" 10000 &&
        $B/cpp/ir/pld-ir build "$PK/static_paths.wire" -o "$PK/static_paths.pldn"; } > "$O/packages-static.log" 2>&1 || { log "  static_paths failed"; bad=1; }
      { python3 -c "import sys; sys.path.insert(0, 'cpp/ir/tests/py'); import bench_builder; bench_builder.scene().write_wire('$PK/w_math.wire')" &&
        $B/cpp/ir/pld-ir build "$PK/w_math.wire" -o "$PK/w_math.pldn"; } > "$O/packages-wmath.log" 2>&1 || { log "  w_math failed"; bad=1; }
      { python3 cpp/scene/perf/camera_grid.py "$PK" &&
        $B/cpp/ir/pld-ir build "$PK/camera_grid.wire" -o "$PK/camera_grid.pldn"; } > "$O/packages-camera.log" 2>&1 || { log "  camera_grid failed"; bad=1; }
      log "packages: the morph scene and the examples, through a daemon of this checkout"
      python3 cpp/scene/perf/morph_algebra/scene.py --build --out "$PK/src-morph_algebra" > "$O/packages-morph.log" 2>&1 &&
        cp "$PK/src-morph_algebra/scene.pldn" "$PK/morph_algebra.pldn" || { log "  morph_algebra failed"; bad=1; }
      while read -r d flags; do
        [ -n "$d" ] || continue
        flags=${flags%%#*}
        # shellcheck disable=SC2086
        python3 examples/$d/scene.py --build $flags --out "$PK/src-$d" > "$O/packages-ex-$d.log" 2>&1 &&
          cp "$PK/src-$d/scene.pldn" "$PK/$d.pldn" || { log "  example $d failed"; bad=1; }
      done < <(grep -v '^#' examples/SUPPORTED)
      log "packages: foundation_seams' read-driven plot and its base"
      python3 cpp/scene/perf/plot_edit.py "$PK/src-plot" > "$O/packages-plot.log" 2>&1 || { log "  plot_edit failed"; bad=1; }
      for n in foundation_seams_base foundation_seams_plot; do
        python3 "$PK/src-plot/$n/scene.py" --build --size 640x360 --out "$PK/src-plot/$n.out" >> "$O/packages-plot.log" 2>&1 &&
          cp "$PK/src-plot/$n.out/scene.pldn" "$PK/$n.pldn" || { log "  $n failed"; bad=1; }
      done
      rm -f "${PK:?}"/*.wire
      (cd "$PK" && $SHA ./*.pldn) > "$O/SHA256.tmp" && mv "$O/SHA256.tmp" "$PK/SHA256" || bad=1
      sed 's/^/  /' "$PK/SHA256"; log "packages: $(ls "$PK"/*.pldn 2>/dev/null | wc -l | tr -d ' ') in $PK"
      return $bad ;;
    shuffle)
      # shellcheck disable=SC2086
      bash cpp/scene/tools/m4/shuffle.sh ${M4_LINK_SEEDS:-1 2 3 4 5 6 7 8 9 10 11 12} ;;
    orderfile)
      bash cpp/scene/tools/m4/orderfile.sh link ;;
    *) echo "prep: no step $1"; return 2 ;;
  esac
}
FAILED=0
for s in "$@"; do
  log "step $s"; step "$s"; rc=$?; echo "$s $rc" >> "$O/done.tmp"; log "step $s rc $rc"
  [ $rc = 0 ] || FAILED=1
  [ $rc = 2 ] && break  # a build failed: what follows reads its binaries
done
mv "$O/done.tmp" "$O/done"
exit $FAILED
