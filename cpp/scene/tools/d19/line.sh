#!/bin/bash
# D19's (C12 N1 M3c) measured line. Usage, from the checkout inside tools/env, detached:
#   bash cpp/scene/tools/d19/detach.sh .m3c/line-<host>.log bash cpp/scene/tools/d19/line.sh cpu|mini <base-checkout> <rounds>
# One cost process at a time, each under tools/measure behind its own gate (palladion-cpu: one-minute
# load below 16; mini: below 4), self-check off, own runtime directory, one describing worker (cost's
# own; its timed second worker takes the frames in turn, as at M3b). M3c's binary is this checkout's
# build/release/bin/pld-scene; M3b's is <base-checkout>'s, built at 09983751b. Each row prints START
# and END with the load, then the run's JSON to its own file under .m3c/line-<host>/.
set -u
cd "$(dirname "$0")/../../../.."
ROOT=$PWD; HOST=$1; BASE=$2; ROUNDS=$3
OUT=$ROOT/.m3c/line-$HOST; mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR=$ROOT/.m3c/runtime; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
export PALLADION_SELF_CHECK=0
PK=$ROOT/.m3c/pk
M3C=$ROOT/build/release/bin/pld-scene; M3B=$BASE/build/release/bin/pld-scene
LIMIT=16; [ "$HOST" = mini ] && LIMIT=4
load() { if [ -r /proc/loadavg ]; then cut -d' ' -f1 /proc/loadavg; else sysctl -n vm.loadavg | awk '{print $2}'; fi; }
gate() {
  for i in $(seq 1 120); do
    l=$(load); awk -v l="$l" -v m=$LIMIT 'BEGIN{exit !(l < m)}' && return 0
    [ "$i" = 1 ] && { echo "[$(date -u +%H:%M:%SZ)] gate: load $l, waiting for below $LIMIT"; }
    sleep 30
  done
  echo "[$(date -u +%H:%M:%SZ)] gate: load $(load) after 60 minutes: stopping"; exit 3
}
row() {  # row <name> <binary> <package> <steps> [flags]
  local name=$1 bin=$2 pkg=$3 steps=$4; shift 4
  gate
  echo "[$(date -u +%H:%M:%SZ)] START $name load $(load)"
  tools/measure "$bin" cost "$PK/$pkg.pldn" --steps "$steps" "$@" > "$OUT/$name.json" 2>&1
  local rc=$?
  echo "[$(date -u +%H:%M:%SZ)] END $name rc $rc load $(load)"
}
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
echo "[$(date -u +%H:%M:%SZ)] line done"
touch "$OUT/done"
