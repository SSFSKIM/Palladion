#!/bin/bash
# N1's scene-values gate job (the plan's D14; ci/jobs.d/n1.toml), from the checkout root inside tools/env:
#   scene_values.sh [--workload-frames full|some|first|auto] [--no-tripwire] <out dir> <package root>...
# --workload-frames says how much of each D9 workload is verified (the frame lists below): all of it; `some`, as many
# frames as show each kind of step it takes; `first`, fewer still, the mac job's share; or `auto`, all of it where the
# change under test touches what these values come from (the area frame-values of ci/areas.toml, by $PALLADION_GATE_CHANGED)
# or that can't be told, and else `some`. --no-tripwire leaves the tripwire to `unit` (ci/jobs.d/n1.toml says why). The
# defaults run all.
# Each package root holds the scenes of examples/SUPPORTED as `replay` keeps them (<root>/<scene>/run/scene.pldn) or
# as files (<root>/<scene>.pldn); one that an earlier root has byte for byte is verified there. With the self-check on (PALLADION_SELF_CHECK=1): for each root and scene,
# `pld-scene verify --all-modes` and `pld-scene sheet`; the workloads of D9 built here (static_paths at 10^4, the
# W-math-sized scene, glyph tiling at 715 and 7,143 copies, read_leaf's two packages; pld-ir and a test binary, no
# daemon) and verified the same way, the long ones over their first frames; and D2's tripwire with D19's census
# (pld_scene_test's Mirrors.* and ReadersCensus.*). One line per check in <out dir>/scene-values.txt, each check's
# output beside it; exits 1 when any check failed. Packages built here go to a scratch directory removed at the end.
set -u
cd "$(dirname "$0")/../../../.." || exit 1
WFRAMES=full; TRIPWIRE=1
while [ $# -gt 0 ]; do
  case $1 in
    --workload-frames) WFRAMES=$2; shift 2 ;;
    --no-tripwire) TRIPWIRE=0; shift ;;
    *) break ;;
  esac
done
if [ "$WFRAMES" = auto ]; then
  case " ${PALLADION_GATE_CHANGED-frame-values} " in *" frame-values "*) WFRAMES=full ;; *) WFRAMES=some ;; esac
fi
case $WFRAMES in full|some|first) ;; *) echo "scene_values: --workload-frames full|some|first|auto"; exit 2 ;; esac
OUT=$1; shift; mkdir -p "$OUT/logs"
[ $# -gt 0 ] || { echo "scene_values: no package root"; exit 2; }
B=build/release
L=(); [ -n "${PALLADION_BUILD_LOAD:-}" ] && L=(-- -l "$PALLADION_BUILD_LOAD")
SUM=$OUT/scene-values.txt; : > "$SUM"
FAILED=0
note() { echo "$*" | tee -a "$SUM"; }
check() {  # check <name> <command...>: its output to logs/<name>.txt, a line in the summary
  local name=$1; shift
  local t0=$SECONDS
  "$@" > "$OUT/logs/$name.txt" 2>&1; local rc=$?
  note "$( [ $rc = 0 ] && echo pass || echo FAIL) $name ($((SECONDS - t0)) s)"
  [ $rc = 0 ] || { FAILED=1; tail -5 "$OUT/logs/$name.txt"; }
}
cmake --preset release > "$OUT/logs/configure.txt" 2>&1 &&
  cmake --build --preset release --target pld-scene pld-ir pld_eval_paths_test pld_scene_test ${L[@]+"${L[@]}"} > "$OUT/logs/build.txt" 2>&1 ||
  { note "FAIL build"; tail -20 "$OUT/logs/build.txt"; exit 1; }
export PALLADION_SELF_CHECK=1

[ $TRIPWIRE = 1 ] && check tripwire $B/cpp/scene/pld_scene_test --gtest_filter='Mirrors.*:ReadersCensus.*'

package() { local p=$1/$2/run/scene.pldn; [ -f "$p" ] || p=$1/$2.pldn; echo "$p"; }  # package <root> <scene>
n=0; ROOTS=()
for root in "$@"; do
  n=$((n + 1))
  while read -r d _; do
    [ -n "$d" ] || continue
    p=$(package "$root" "$d")
    k=0
    for r in ${ROOTS[@]+"${ROOTS[@]}"}; do
      k=$((k + 1)); cmp -s "$p" "$(package "$r" "$d")" && { note "same root$n-$d: root$k's package, byte for byte"; continue 2; }
    done
    if [ ! -f "$p" ]; then note "FAIL root$n-$d: no package under $root"; FAILED=1; continue; fi
    check "root$n-$d-verify" $B/bin/pld-scene verify "$p" --all-modes
    check "root$n-$d-sheet" $B/bin/pld-scene sheet "$p"
  done < <(grep -v '^#' examples/SUPPORTED)
  ROOTS+=("$root")
done

# The workloads of D9, built here (their builders start Python: the SDK's bytecode first, issue #293).
W=$(mktemp -d "${TMPDIR:-/tmp}/scene-values.XXXXXX") || exit 2
trap 'rm -rf "${W:?}"' EXIT
env -u PYTHONDONTWRITEBYTECODE python3 -m compileall -q python/palladion > /dev/null
{ PLD_GLYPH_WRITE="$W" $B/cpp/eval/pld_eval_paths_test --gtest_also_run_disabled_tests \
    --gtest_filter=GlyphTiling.DISABLED_WritePackages &&
  python3 perf/workloads/static_paths/static_paths.py "$W" 10000 &&
  $B/cpp/ir/pld-ir build "$W/static_paths.wire" -o "$W/static_paths.pldn" &&
  python3 -c "import sys; sys.path.insert(0, 'cpp/ir/tests/py'); import bench_builder; bench_builder.scene().write_wire('$W/w_math.wire')" &&
  $B/cpp/ir/pld-ir build "$W/w_math.wire" -o "$W/w_math.pldn" &&
  python3 perf/workloads/read_leaf/leaf.py "$W" 200 &&
  $B/cpp/ir/pld-ir build "$W/leaf-time.wire" -o "$W/leaf-time.pldn" &&
  $B/cpp/ir/pld-ir build "$W/leaf-read.wire" -o "$W/leaf-read.pldn"; } > "$OUT/logs/workloads-build.txt" 2>&1 ||
  { note "FAIL workloads-build"; FAILED=1; }
if [ $WFRAMES = full ]; then
  WL=("static_paths 0:60" "w_math 0:240" "glyph_tiling_715_glyph 0:24" "glyph_tiling_7143_glyph 0:4" "leaf-time" "leaf-read")
elif [ $WFRAMES = some ]; then  # static_paths and the tilings stand still from their second frame on; one of w_math's beats ends at 60
  WL=("static_paths 0:6" "w_math 48:72" "glyph_tiling_715_glyph 0:4" "glyph_tiling_7143_glyph 0:2" "leaf-time 0:60"
      "leaf-read 0:60")
else
  WL=("static_paths 0:6" "w_math 0:24" "glyph_tiling_715_glyph 0:4" "glyph_tiling_7143_glyph 0:1" "leaf-time 0:12"
      "leaf-read 0:12")
fi
note "workloads: $WFRAMES frames; tripwire: $( [ $TRIPWIRE = 1 ] && echo run || echo left to unit)"
for w in "${WL[@]}"; do
  set -- $w
  f=$W/$1.pldn; [ -f "$f" ] || { note "FAIL $1: not built"; FAILED=1; continue; }
  check "$1-verify" $B/bin/pld-scene verify "$f" --all-modes ${2:+--frames $2}
  check "$1-sheet" $B/bin/pld-scene sheet "$f"
done
note "scene-values: $( [ $FAILED = 0 ] && echo passed || echo FAILED)"
exit $FAILED
