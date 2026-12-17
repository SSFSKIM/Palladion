#!/bin/bash
# qslice4.sh: M3d's timed comparison cut to what the peer's three-head W-math 8-step retime (14:20-15:00Z, which keeps
# n1_first_frame and n1_after_first over aba038f61, d385638e4 and ab530b5a2) does not take: qslice3.sh less its first block.
# C12's writer books it by name; launched only on N1's author's go, from that retime's done-marker, ending by SLICE_END.
# Run detached from palladion-cpu's ~/c1/c12-n1-m3d with the host to ourselves. Two heads: M3d's twelve links (shuffle.sh,
# build/shuffle/seeds/s<seed>/pld-scene, each PROVENANCE naming the commit they were built at, which M3D_LINKS must
# prefix: dcae33086, the code of ab530b5a2) and #421's head's twelve (~/c1/c12-n1-m3c-levers-c, M3c's links at d385638e4;
# BASE names another checkout under ~/c1 once #421 merges main). One row per seed per head, on the schema-32 packages
# (~/c1/c12-n1-m3c-levers-b/.m3c/pk32, read only), in three blocks, the most-needed first:
#   w8p  W-math at 8 steps --production-only, seeds 1-12: production alone in its own process (the first frame's floor);
#   deep deep 7,143 at 8 steps, seeds 1-6: later frames (the previous bar's row);
#   w1   W-math at 1 step, seeds 1-12: later frames (the previous bar's row).
# Within a block interleaved by seed, the head order mirrored by seed (M3d then base on odd seeds, base then M3d on even).
# 60 rows, about 27 to 30 minutes (from qslice2's rows: deep 59 s, W-math at 1 step 8 s, production alone about 28 s).
# Each row one cost process under tools/measure, self-check off, its own runtime directory, a per-row gate (one-minute load
# below 16), no row at or after SLICE_END (HH:MM:SS UTC) if set (exit 4); binaries and packages stamped before and after.
# Done-marker .m3d/qslice4/done (or .m3d/qslice4/stopped). Read back with table3.py .m3d/qslice4.
set -u
cd "$HOME/c1/c12-n1-m3d" || exit 1
C1=$HOME/c1; P32=$C1/c12-n1-m3c-levers-b/.m3c/pk32; M=$PWD; N=$C1/${BASE:-c12-n1-m3c-levers-c}
: "${M3D_LINKS:?set M3D_LINKS to the M3d commit the links were built at}"
for s in 1 2 3 4 5 6 7 8 9 10 11 12; do
  grep -q "^checkout c12-n1-m3d synced at $M3D_LINKS" "build/shuffle/seeds/s$s/PROVENANCE" 2>/dev/null ||
    { echo "CHECK FAILED: s$s's PROVENANCE does not name $M3D_LINKS"; exit 2; }
done
OUT=$PWD/.m3d/qslice4; rm -rf "$OUT"; mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR=$PWD/.m3d/runtime-qslice4; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
export PALLADION_SELF_CHECK=0
bin() { echo "${!1}/build/shuffle/seeds/s$2/pld-scene"; }
stamps() { for h in M N; do for s in 1 2 3 4 5 6 7 8 9 10 11 12; do f=$(bin $h $s); [ -x "$f" ] || { echo "missing $f"; exit 2; }; echo "[$(date -u +%H:%M:%SZ)] $h s$s $f $( [ $h = M ] && grep -o "synced at [0-9a-f]*" "$(dirname "$f")/PROVENANCE" | cut -c1-22 || echo "at $(cat ${!h}/.pld-sync-commit | cut -c1-12)"): built $(date -u -r "$f" +%FT%TZ) sha256 $(sha256sum "$f" | cut -c1-16)"; done; done; }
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
echo "M3d $M (checkout at $(cat $M/.pld-sync-commit), links at $M3D_LINKS); base $N at $(cat $N/.pld-sync-commit)"
stamps
for blk in w8p deep w1; do
  seeds="1 2 3 4 5 6 7 8 9 10 11 12"; [ $blk = deep ] && seeds="1 2 3 4 5 6"
  for s in $seeds; do
    heads="M N"; [ $((s % 2)) = 1 ] || heads="N M"
    for h in $heads; do lab=$( [ $h = M ] && echo m3d || echo base ); b=$(bin $h $s)
      case $blk in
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
