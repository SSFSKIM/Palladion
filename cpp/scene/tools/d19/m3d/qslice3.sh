#!/bin/bash
# qslice3.sh: M3d's timed comparison (C12's writer books it by name; never run before), modelled on M3c's qslice2.sh, run
# detached from palladion-cpu's ~/c1/c12-n1-m3d with the host to ourselves. Two heads, each compiled with
# -ffunction-sections and linked 12 times by lld with --shuffle-sections='.text*=<seed>' (shuffle.sh; build/shuffle/seeds/
# s<seed>/pld-scene): M3d (this checkout, synced at M3D_HEAD, which the script checks) and #421's head (~/c1/c12-n1-m3c-levers-c,
# M3c's twelve links at d385638e4, the code of #421's head 45aa06eca; BASE names another checkout under ~/c1 once #421 merges
# main). One row per seed per head, on the schema-32 packages (~/c1/c12-n1-m3c-levers-b/.m3c/pk32, read only), in four blocks,
# the most-needed first:
#   w8   W-math at 8 steps, seeds 1-12: N1's first frame (the row M3d exists for) and later frames, production beside;
#   w8p  W-math at 8 steps --production-only, seeds 1-12: production alone in its own process (the first frame's floor);
#   deep deep 7,143 at 8 steps, seeds 1-6: later frames (the previous bar's row);
#   w1   W-math at 1 step, seeds 1-12: later frames (the previous bar's row).
# Within a block interleaved by seed, the head order mirrored by seed (M3d then base on odd seeds, base then M3d on even).
# Prepared: run cpp/scene/tools/d19/m3d/shuffle.sh c12-n1-m3d <M3d head> 16 1 2 3 4 5 6 7 8 9 10 11 12 first (untimed).
# 84 rows, about 40 to 45 minutes (qslice2's 60 rows took 29). Each row one cost process under tools/measure, self-check off,
# its own runtime directory, a per-row gate (one-minute load below 16), no row at or after SLICE_END (HH:MM:SS UTC) if set
# (exit 4); binaries and packages stamped before and after. A head's figure is the median of its seed rows (table3.py .m3d/qslice3).
set -u
cd "$HOME/c1/c12-n1-m3d" || exit 1
C1=$HOME/c1; P32=$C1/c12-n1-m3c-levers-b/.m3c/pk32; M=$PWD; N=$C1/${BASE:-c12-n1-m3c-levers-c}
: "${M3D_HEAD:?set M3D_HEAD to the M3d commit the links were built at}"
case "$(cat .pld-sync-commit)" in "$M3D_HEAD"*) ;; *) echo "CHECK FAILED: synced at $(cat .pld-sync-commit), not $M3D_HEAD"; exit 2 ;; esac
OUT=$PWD/.m3d/qslice3; rm -rf "$OUT"; mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR=$PWD/.m3d/runtime-qslice3; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
export PALLADION_SELF_CHECK=0
bin() { echo "${!1}/build/shuffle/seeds/s$2/pld-scene"; }
stamps() { for h in M N; do for s in 1 2 3 4 5 6 7 8 9 10 11 12; do f=$(bin $h $s); [ -x "$f" ] || { echo "missing $f"; exit 2; }; echo "[$(date -u +%H:%M:%SZ)] $h s$s $f at $(cat ${!h}/.pld-sync-commit | cut -c1-12): built $(date -u -r "$f" +%FT%TZ) sha256 $(sha256sum "$f" | cut -c1-16)"; done; done; }
load() { cut -d' ' -f1 /proc/loadavg; }
END_AT=; [ -z "${SLICE_END:-}" ] || END_AT=$(date -u -d "$(date -u +%F) $SLICE_END" +%s) || exit 2
FAILED=0
row() {  # row <name> <binary> <package> <steps> [flags]
  local name=$1 b=$2 pkg=$3 steps=$4; shift 4
  for i in $(seq 1 20); do
    awk -v l="$(load)" 'BEGIN{exit !(l < 16)}' && break
    [ "$i" = 1 ] && echo "[$(date -u +%H:%M:%SZ)] gate: load $(load), waiting for below 16"
    [ "$i" = 20 ] && { echo "[$(date -u +%H:%M:%SZ)] gate: load $(load) after 10 minutes: stopping"; stamps; exit 3; }
    sleep 30
  done
  if [ -n "$END_AT" ] && [ "$(date -u +%s)" -ge "$END_AT" ]; then
    echo "[$(date -u +%H:%M:%SZ)] the end, $SLICE_END, is reached: stopping before $name"; stamps; touch "$OUT/stopped"; exit 4
  fi
  echo "[$(date -u +%H:%M:%SZ)] START $name load $(load)"
  tools/measure "$b" cost "$pkg" --steps "$steps" "$@" > "$OUT/$name.json" 2>&1
  local rc=$?; echo "[$(date -u +%H:%M:%SZ)] END $name rc $rc load $(load)"; [ $rc = 0 ] || FAILED=1
}
D=$P32/glyph_tiling_vzoom_deep_7143.pldn; W=$P32/w_math.pldn
for f in "$D" "$W"; do [ -f "$f" ] || { echo "missing $f"; exit 2; }; echo "package $(sha256sum "$f" | cut -c1-16)… $f"; done
echo "M3d $M at $(cat $M/.pld-sync-commit); base $N at $(cat $N/.pld-sync-commit)"
stamps
for blk in w8 w8p deep w1; do
  seeds="1 2 3 4 5 6 7 8 9 10 11 12"; [ $blk = deep ] && seeds="1 2 3 4 5 6"
  for s in $seeds; do
    heads="M N"; [ $((s % 2)) = 1 ] || heads="N M"
    for h in $heads; do lab=$( [ $h = M ] && echo m3d || echo base ); b=$(bin $h $s)
      case $blk in
        w8) row "s$s-$lab-w_math-s8" "$b" "$W" 8 ;;
        w8p) row "s$s-$lab-w_math-s8-production" "$b" "$W" 8 --production-only ;;
        deep) row "s$s-$lab-deep_7143-s8" "$b" "$D" 8 ;;
        w1) row "s$s-$lab-w_math-s1" "$b" "$W" 1 ;;
      esac
    done
  done
done
stamps
echo "[$(date -u +%H:%M:%SZ)] M3d's comparison done$( [ $FAILED = 0 ] || echo ', with failed rows')"
touch "$OUT/done"; exit $FAILED
