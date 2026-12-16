#!/bin/bash
# D19's (C12 N1 M3c) measured line. Usage, from the checkout inside tools/env, detached:
#   bash cpp/scene/tools/d19/detach.sh .m3c/line-<host>.log bash cpp/scene/tools/d19/line.sh cpu|mini <base-checkout> <rounds>
# The levers' retake (its own rows, below): cpu-retake|mini-retake, the packages read from M3C_PK
# (required, no default: a checkout's .m3c/pk may hold an older schema's; the directory chain.sh's
# retake-prep checks and hashes, on palladion-cpu the chain's .m3c/pk-head, every package built at the
# lever head, C3's five by c3-packages). Its baseline
# is <base-checkout>'s pld-scene at chain.sh's BASE_HEAD (C3's stroke view and A2, which the levers
# merge and their readers build, without the levers), which reads the same schema-31 files; chain.sh's retake-prep checks the base's head and builds it. The retake builds both binaries first (incremental) and prints each with
# its checkout's head and its build time, before its rows and after them; a failed build stops it (exit
# 2), and a row that fails makes it exit 1. Each floor row's production alone is `cost --production-only`
# of the binary under test in its own process, in the same sitting as its pair and mirrored around it by
# round (design 17: a before-and-after figure is an interleaved pair of one sitting). The baseline's
# pld-scene has no such mode, so a baseline row carries its interleaved production only; production's
# source is the same in both binaries (every cpp/ file they differ in is under cpp/scene/).
# The measured line (cpu|mini, M3c's, before the levers) compared M3c with M3b's pld-scene at 09983751b,
# <base-checkout> then; that baseline is retired, and its figures are not compared with the retake's.
# One cost process at a time, each under tools/measure behind its own gate (palladion-cpu: one-minute
# load below 16; mini: below 4), self-check off, own runtime directory, one describing worker (cost's
# own; its timed second worker takes the frames in turn, as at M3b). The binary under test is this
# checkout's build/release/bin/pld-scene. Each row prints START and END with the load, then the run's
# JSON to its own file under .m3c/line-<host>/.
set -u
cd "$(dirname "$0")/../../../.."
ROOT=$PWD; HOST=$1; BASE=$2; ROUNDS=$3
OUT=$ROOT/.m3c/line-$HOST; mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR=$ROOT/.m3c/runtime; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
export PALLADION_SELF_CHECK=0
PK=${M3C_PK:-$ROOT/.m3c/pk}
# The retake reads only packages named for it (built at the head; a checkout's .m3c/pk may hold an
# older schema's): no default.
case $HOST in cpu-retake|mini-retake) [ -n "${M3C_PK:-}" ] || { echo "line: $HOST needs M3C_PK" >&2; exit 2; } ;; esac
M3C=$ROOT/build/release/bin/pld-scene; M3B=$BASE/build/release/bin/pld-scene
LIMIT=16; case $HOST in mini|mini-retake) LIMIT=4 ;; esac
load() { if [ -r /proc/loadavg ]; then cut -d' ' -f1 /proc/loadavg; else sysctl -n vm.loadavg | awk '{print $2}'; fi; }
# M3C_RETAKE_END (HH:MM:SS, UTC, today): no row starts at or after it, and a gate waiting reaches it and
# stops; the line then stops with exit 4, the rows already ended kept. Set it to a booking's hard end
# less the longest row, so the row in flight ends inside the booking. Unset: no end.
END_AT=
if [ -n "${M3C_RETAKE_END:-}" ]; then
  END_AT=$(date -u -d "$(date -u +%F) $M3C_RETAKE_END" +%s 2>/dev/null ||
           date -u -j -f "%Y-%m-%d %H:%M:%S" "$(date -u +%F) $M3C_RETAKE_END" +%s 2>/dev/null) ||
    { echo "line: M3C_RETAKE_END is HH:MM:SS, not $M3C_RETAKE_END" >&2; exit 2; }
fi
past_end() {
  [ -n "$END_AT" ] && [ "$(date -u +%s)" -ge "$END_AT" ] || return 0
  echo "[$(date -u +%H:%M:%SZ)] the end, $M3C_RETAKE_END, is reached: stopping before $1"
  [ -z "${M3C:-}" ] || stamp "$M3C" "$ROOT"; [ -z "${M3B:-}" ] || [ ! -e "$M3B" ] || stamp "$M3B" "$BASE"
  touch "$OUT/stopped"; exit 4
}
gate() {
  for i in $(seq 1 120); do
    past_end "${1:-a row}"
    l=$(load); awk -v l="$l" -v m=$LIMIT 'BEGIN{exit !(l < m)}' && return 0
    [ "$i" = 1 ] && { echo "[$(date -u +%H:%M:%SZ)] gate: load $l, waiting for below $LIMIT"; }
    sleep 30
  done
  echo "[$(date -u +%H:%M:%SZ)] gate: load $(load) after 60 minutes: stopping"; exit 3
}
FAILED=0
SHA=sha256sum; command -v sha256sum > /dev/null || SHA="shasum -a 256"
head_of() {  # as chain.sh's: the commit (or what tools/on synced) and a digest of the cpp/ sources
  ( cd "$1" || exit
    if git rev-parse HEAD > /dev/null 2>&1; then
      echo "$(git rev-parse --short=12 HEAD)$( [ -n "$(git status --short -uno)" ] && echo ' (dirty)'), cpp digest $(git ls-files cpp | LC_ALL=C sort | xargs $SHA | $SHA | cut -c1-16)"
    else
      echo "synced at $(cat .pld-sync-commit 2>/dev/null || echo unknown), cpp digest $(grep '^cpp/' .pld-sync-manifest | LC_ALL=C sort | xargs $SHA | $SHA | cut -c1-16)"
    fi )
}
stamp() { echo "[$(date -u +%H:%M:%SZ)] $1 at $(head_of "$2"): built $(date -u -r "$1" +%Y-%m-%dT%H:%M:%SZ)"; }
build_in() {  # build_in <checkout>: its pld-scene, incremental; the line stops if it fails
  echo "[$(date -u +%H:%M:%SZ)] build pld-scene in $1 at $(head_of "$1")"
  ( cd "$1" && { [ -f build/release/build.ninja ] || cmake --preset release > /dev/null; } &&
    cmake --build --preset release --target pld-scene -- -j${M3C_JOBS:-16} > "$OUT/build-$(basename "$1").log" 2>&1 ) ||
    { echo "[$(date -u +%H:%M:%SZ)] build failed in $1: stopping"; exit 2; }
}
row() {  # row <name> <binary> <package> <steps> [flags]
  local name=$1 bin=$2 pkg=$3 steps=$4; shift 4
  gate "$name"
  echo "[$(date -u +%H:%M:%SZ)] START $name load $(load)"
  tools/measure "$bin" cost "$PK/$pkg.pldn" --steps "$steps" "$@" > "$OUT/$name.json" 2>&1
  local rc=$?
  echo "[$(date -u +%H:%M:%SZ)] END $name rc $rc load $(load)"
  [ $rc = 0 ] || FAILED=1
}
alone() {  # alone <name> <package> <steps>: production alone, in its own process of the lever binary
  # M3C_RETAKE_ALONE_ROUNDS: the rounds production alone runs in, the first N (default every round;
  # 1 measures it in round 1 only, a reference beside the paired rows, which keep every round).
  [ "$r" -le "${M3C_RETAKE_ALONE_ROUNDS:-$ROUNDS}" ] || return 0
  local name=$1 pkg=$2 steps=$3
  gate "$name"
  echo "[$(date -u +%H:%M:%SZ)] START $name load $(load)"
  tools/measure "$M3C" cost "$PK/$pkg.pldn" --steps "$steps" --production-only > "$OUT/$name.json" 2>&1
  local rc=$?
  echo "[$(date -u +%H:%M:%SZ)] END $name rc $rc load $(load)"
  [ $rc = 0 ] || FAILED=1
}
if [ "$HOST" = cpu-retake ] || [ "$HOST" = mini-retake ]; then
  # The levers' retake (M3C is the lever binary here). Per round, in order:
  #   cpu: the regime rows (vzoom_cross and vzoom_deep at 715 and 7,143, 1 and 8 steps, the lever binary and
  #   the baseline's alternating by round); property 5's floor rows (vpan and vzoom at 715 and 7,143, root_rank
  #   at 715 and 7,143, the cut plots, create_plot_sampled and W-math, 1 and 8 steps), each with
  #   production alone; the baseline beside the vpan and vzoom rows; cost_plotscut_pan at 8 steps with the baseline's
  #   binary beside; and the stretch bound off at 1 step on the four 7,143 camera tilings.
  #   mini: vpan and vzoom at 7,143, 1 and 8 steps, the lever binary and the baseline's, each with production alone.
  build_in "$ROOT"; build_in "$BASE"
  stamp "$M3C" "$ROOT"; stamp "$M3B" "$BASE"
  for r in $(seq 1 "$ROUNDS"); do
    if [ $((r % 2)) = 1 ]; then order="lev base"; else order="base lev"; fi
    # Production alone mirrors its pair (design 17: one sitting, interleaved): before it in odd rounds,
    # after it in even ones, so it sits beside the lever row either way.
    early() { [ $((r % 2)) = 1 ] && alone "$@"; true; }; late() { [ $((r % 2)) = 0 ] && alone "$@"; true; }
    if [ "$HOST" = cpu-retake ]; then
      for t in vzoom_cross_715 vzoom_cross_7143 vzoom_deep_715 vzoom_deep_7143; do for s in 1 8; do
        early "r$r-alone-$t-s$s" "glyph_tiling_$t" $s
        for b in $order; do bin=$M3C; [ $b = base ] && bin=$M3B; row "r$r-$b-$t-s$s" "$bin" "glyph_tiling_$t" $s; done
        late "r$r-alone-$t-s$s" "glyph_tiling_$t" $s
      done; done
      for p in glyph_tiling_vpan_715 glyph_tiling_vpan_7143 glyph_tiling_vzoom_715 glyph_tiling_vzoom_7143 \
               glyph_tiling_root_rank_715 glyph_tiling_root_rank_7143 cost_plotscut_pan cost_plotsxcut_pan \
               create_plot_sampled w_math; do
        for s in 1 8; do
          # M3C_RETAKE_ONLY_ROUNDS: the lever-only floor rows (no baseline beside them) and their production
          # alone run in the first N rounds (default every round); the pairs keep every round.
          case $p/$s in glyph_tiling_vpan_*|glyph_tiling_vzoom_*|cost_plotscut_pan/8) ;;
            *) [ "$r" -le "${M3C_RETAKE_ONLY_ROUNDS:-$ROUNDS}" ] || continue ;; esac
          early "r$r-alone-$p-s$s" $p $s
          case $p in
            glyph_tiling_vpan_*|glyph_tiling_vzoom_*|cost_plotscut_pan)
              if [ $p != cost_plotscut_pan ] || [ $s = 8 ]; then
                for b in $order; do bin=$M3C; [ $b = base ] && bin=$M3B; row "r$r-$b-$p-s$s" "$bin" $p $s; done
              else
                row "r$r-lev-$p-s$s" "$M3C" $p $s
              fi ;;
            *) row "r$r-lev-$p-s$s" "$M3C" $p $s ;;
          esac
          late "r$r-alone-$p-s$s" $p $s
        done
      done
      [ "$r" -le "${M3C_RETAKE_ONLY_ROUNDS:-$ROUNDS}" ] &&
      for t in vpan_7143 vzoom_7143 vzoom_cross_7143 vzoom_deep_7143; do
        row "r$r-lev-$t-s1-nostretch" "$M3C" "glyph_tiling_$t" 1 --no-stretch
      done
    else
      for t in vpan_7143 vzoom_7143; do for s in 1 8; do
        early "r$r-alone-$t-s$s" "glyph_tiling_$t" $s
        for b in $order; do bin=$M3C; [ $b = base ] && bin=$M3B; row "r$r-$b-$t-s$s" "$bin" "glyph_tiling_$t" $s; done
        late "r$r-alone-$t-s$s" "glyph_tiling_$t" $s
      done; done
    fi
  done
  stamp "$M3C" "$ROOT"; stamp "$M3B" "$BASE"
  echo "[$(date -u +%H:%M:%SZ)] line done$( [ $FAILED = 0 ] || echo ', with failed rows')"
  touch "$OUT/done"
  exit $FAILED
fi
for r in $(seq 1 "$ROUNDS"); do
  # Rows 1 (cpu and mini) and 5 (cpu): beside M3b's binary, the two alternating in order by round.
  if [ "$HOST" = cpu ]; then SETS="vpan_715 vpan_7143 vzoom_715 vzoom_7143 vzoom_cross_7143 vzoom_deep_7143"; else SETS="vpan_715 vpan_7143 vzoom_715 vzoom_7143"; fi
  for t in $SETS; do for s in 1 8; do
    if [ $((r % 2)) = 1 ]; then order="m3c m3b"; else order="m3b m3c"; fi
    for b in $order; do
      bin=$M3C; [ $b = m3b ] && bin=$M3B
      row "r$r-$b-$t-s$s" "$bin" "glyph_tiling_$t" $s
    done
  done; done
  if [ "$HOST" = cpu ]; then
    # Rows 2-4: M3c and production only.
    for p in glyph_tiling_root_rank_715 glyph_tiling_root_rank_7143 cost_plotscut_pan cost_plotsxcut_pan create_plot_sampled w_math; do
      for s in 1 8; do row "r$r-m3c-$p-s$s" "$M3C" $p $s; done
    done
    # Row 6: the stretch bound off, 1 step.
    for t in vpan_715 vpan_7143 vzoom_715 vzoom_7143 vzoom_cross_7143 vzoom_deep_7143; do
      row "r$r-m3c-$t-s1-nostretch" "$M3C" "glyph_tiling_$t" 1 --no-stretch
    done
  else
    for s in 1 8; do row "r$r-m3c-w_math-s$s" "$M3C" w_math $s; done
  fi
done
echo "[$(date -u +%H:%M:%SZ)] line done$( [ $FAILED = 0 ] || echo ', with failed rows')"
touch "$OUT/done"
exit $FAILED
