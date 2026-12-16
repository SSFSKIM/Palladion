#!/bin/bash
# N1's M4 (C12): the timed batch, from the checkout root inside tools/env, launched detached on a host held to the
# batch alone (palladion-cpu in a booked slice; the mini under its gate job), or untimed as the rehearsal on
# palladion-eng1. Reads what prep.sh made: the packages in $M4_PK (.m4/pk) and the links named by M4_LINKS.
#   RUN=<name> [M4_BLOCKS="verdict random floor threads open reruns"] [M4_SEEDS="1 2 ..."] [M4_PKGS="..."]
#   [M4_LINKS=build/shuffle/seeds/s%s/pld-scene] [M4_LOAD_MAX=16] [SLICE_END=HH:MM:SS] [M4_COMMIT=<commit>]
#   bash cpp/scene/tools/m4/batch.sh
# Blocks (one pld-scene process a row; a row per link seed, interleaved by seed: every row of the block for seed 1,
# then for seed 2, ...; the seed's link runs both sides, so each row compares N1 with production on one layout):
#   verdict  spike C's verdict rows: `cost` at 1 and 8 shutter steps on vertex_form, foundation_seams, the morph
#            scene, the camera scene, W-math (frames 0-599), static_paths 10^4 (0-199) and glyph tiling 10^5
#            (7,143 glyphs, 0-23); 12 seeds
#   random   the same rows at random access (`--order random`, the same asked frames on every seed); 12 seeds
#   floor    the same packages at 1 step: random access, every step varying, no memo; 12 seeds
#   threads  `threads` from 1 thread to every core on W-math, the camera scene, vertex_form and the morph scene, at
#            1 and 8 steps; 3 seeds
#   open     `open` (its first frame at 1 step) and `sheet` (12 frames, cold) on every package; 12 seeds
#   reruns   `reruns` on foundation_seams' read-driven plot and its base at 1 and 8 steps: counts, untimed; 1 seed
# M4_SEEDS overrides a block's seeds (a slice of a block); M4_PKGS narrows its packages. M4_LINKS names the
# binary per seed (%s the seed): build/shuffle/seeds/s%s/pld-scene on Linux; on the mini build/release/bin/pld-scene
# (no %s: one link, the seeds then rounds of it) or the order-file links. Every row: one process under
# tools/measure, PALLADION_SELF_CHECK=0, a one-minute load below M4_LOAD_MAX before it starts (waiting up to 10
# minutes, else the run stops, exit 3), none started at or after SLICE_END (exit 4, marker `stopped`). The run has its
# own runtime directory. Binaries and packages stamped (sha256) before and after; a stamp that moved fails the run.
# Output .m4/runs/$RUN/: <row>.json, rows.tsv (row, block, start, end, rc, loads), minutes.tsv per block, log,
# done ("rows N failed F stamps same|MOVED stopped 0|2|3|4|5": 0 the blocks ran out; 3 the load gate, 4 SLICE_END,
# 5 the measurement lock). A stopped run's rows before the stop stand; table.py reads only runs whose stamps held. Read back with table.py .m4/runs/<run>...
set -u
cd "$(dirname "$0")/../../../.." || exit 1
ROOT=$PWD
: "${RUN:?set RUN to a name for the run}"
OUT=$ROOT/.m4/runs/$RUN
[ -e "$OUT" ] && { echo "batch: $OUT exists: name another run"; exit 2; }
mkdir -p "$OUT"
PK=${M4_PK:-$ROOT/.m4/pk}; case $PK in /*) ;; *) PK=$ROOT/$PK ;; esac
LINKS=${M4_LINKS:-build/shuffle/seeds/s%s/pld-scene}
BLOCKS=${M4_BLOCKS:-verdict random floor threads open reruns}
LOAD_MAX=${M4_LOAD_MAX:-16}
PALLADION_RUNTIME_DIR=$(mktemp -d "$ROOT/.m4/runtime-$RUN.XXXXXX") || exit 2
chmod 700 "$PALLADION_RUNTIME_DIR"; export PALLADION_RUNTIME_DIR
export PALLADION_SELF_CHECK=0
# The measurement lock: on a booked slice nobody else holds it, so a row waits for it a minute at most, and a row
# that could not take it stops the run (exit 5) rather than start late at a load it did not record.
export PALLADION_MEASURE_WAIT=${M4_MEASURE_WAIT:-60}
SHA=sha256sum; command -v sha256sum > /dev/null || SHA="shasum -a 256"
exec > >(tee -a "$OUT/log") 2>&1
if [ "$(uname -s)" = Darwin ]; then
  load() { sysctl -n vm.loadavg | awk '{print $2}'; }
  end_epoch() { date -u -j -f "%F %T" "$(date -u +%F) $1" +%s; }
else
  load() { cut -d' ' -f1 /proc/loadavg; }
  end_epoch() { date -u -d "$(date -u +%F) $1" +%s; }
fi
now() { date -u +%H:%M:%SZ; }
END_AT=; [ -z "${SLICE_END:-}" ] || END_AT=$(end_epoch "$SLICE_END") || exit 2

VERDICT="vertex_form foundation_seams morph_algebra camera_grid w_math static_paths glyph_tiling_7143_glyph"
THREADS="w_math camera_grid vertex_form morph_algebra"
frames_of() { case $1 in w_math) echo "--frames 0:600" ;; static_paths) echo "--frames 0:200" ;;
  glyph_tiling_7143_glyph) echo "--frames 0:24" ;; glyph_tiling_715_glyph) echo "--frames 0:120" ;; esac; }
seeds_of() { [ -n "${M4_SEEDS:-}" ] && { echo "$M4_SEEDS"; return; }
  case $1 in threads) echo "1 2 3" ;; reruns) echo "1" ;; *) echo "1 2 3 4 5 6 7 8 9 10 11 12" ;; esac; }
pkgs_of() {
  local p
  case $1 in
    verdict | random | floor) p=$VERDICT ;;
    threads) p=$THREADS ;;
    open) p=$(cd "$PK" && ls ./*.pldn | sed 's|^\./||; s|\.pldn$||' | grep -v '^foundation_seams_\(base\|plot\)$' | tr '\n' ' ') ;;
    reruns) p="foundation_seams_base foundation_seams_plot" ;;
  esac
  if [ -n "${M4_PKGS:-}" ]; then for x in $p; do case " $M4_PKGS " in *" $x "*) echo "$x" ;; esac; done; else echo $p; fi
}
bin_of() { printf "$LINKS" "$1"; }

# The stamps: every binary a block's seeds name and every package, before and after.
stamps() {
  local s seen=" " b
  for blk in $BLOCKS; do for s in $(seeds_of $blk); do
    b=$(bin_of "$s"); case "$seen" in *" $b "*) continue ;; esac; seen="$seen$b "
    [ -x "$b" ] || { echo "missing $b"; return 1; }
    echo "$b $($SHA "$b" | cut -c1-16) $( [ -f "$(dirname "$b")/PROVENANCE" ] && grep -o 'synced at [0-9a-f]*' "$(dirname "$b")/PROVENANCE" | cut -c1-22)"
  done; done
  (cd "$PK" && $SHA ./*.pldn | sed 's/^\(.\{16\}\)[0-9a-f]*/\1/')
}
# M4_COMMIT, when set (a timed run): the checkout is synced at that commit, and so is every seed's link (its PROVENANCE).
if [ -n "${M4_COMMIT:-}" ]; then
  case "$(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD)" in "$M4_COMMIT"*) ;;
    *) echo "batch: CHECK FAILED: the checkout is not synced at $M4_COMMIT"; exit 2 ;; esac
  for blk in $BLOCKS; do for s in $(seeds_of $blk); do
    pv=$(dirname "$(bin_of "$s")")/PROVENANCE
    [ ! -f "$pv" ] || grep -q "synced at $M4_COMMIT" "$pv" || { echo "batch: CHECK FAILED: $pv does not name $M4_COMMIT"; exit 2; }
  done; done
fi
stamps > "$OUT/stamps-before.txt" || { cat "$OUT/stamps-before.txt"; echo "batch: a binary is missing"; exit 2; }
echo "[$(now)] batch $RUN at $(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD): blocks $BLOCKS; links $LINKS; load $(load)"
cat "$OUT/stamps-before.txt"
printf "row\tblock\tstart\tend\trc\tload_before\tload_after\n" > "$OUT/rows.tsv"
FAILED=0; ROWS=0
row() {  # row <block> <name> <seed> <pld-scene args...>
  local blk=$1 name=$2 seed=$3; shift 3
  local i l0 t0 t1 rc
  for i in $(seq 1 21); do
    awk -v l="$(load)" -v m="$LOAD_MAX" 'BEGIN{exit !(l < m)}' && break
    [ "$i" = 1 ] && echo "[$(now)] gate: load $(load), waiting for below $LOAD_MAX"
    [ "$i" = 21 ] && { echo "[$(now)] gate: load $(load) after 10 minutes: stopping"; finish 3; }
    sleep 30
  done
  if [ -n "$END_AT" ] && [ "$(date -u +%s)" -ge "$END_AT" ]; then
    echo "[$(now)] the slice's end, $SLICE_END, is reached: stopping before $name"; touch "$OUT/stopped"; finish 4
  fi
  l0=$(load); t0=$(date -u +%s)
  tools/measure "$(bin_of "$seed")" "$@" > "$OUT/$name.json" 2> "$OUT/$name.err"
  rc=$?; t1=$(date -u +%s)
  if [ $rc = 75 ] && grep -q "not locked within" "$OUT/$name.err"; then
    echo "[$(now)] $name: the measurement lock was held by another run: stopping"; rm -f "$OUT/$name.json"; finish 5
  fi
  ROWS=$((ROWS + 1))
  printf "%s\t%s\t%s\t%s\t%s\t%s\t%s\n" "$name" "$blk" "$t0" "$t1" "$rc" "$l0" "$(load)" >> "$OUT/rows.tsv"
  echo "[$(now)] $name rc $rc $((t1 - t0)) s load $l0"
  [ $rc = 0 ] || FAILED=$((FAILED + 1))
}
finish() {
  local same=same
  stamps > "$OUT/stamps-after.txt"; cmp -s "$OUT/stamps-before.txt" "$OUT/stamps-after.txt" || { same=MOVED; FAILED=$((FAILED + 1)); }
  awk -F'\t' 'NR > 1 {s[$2] += $4 - $3; n[$2]++} END {for (b in s) printf "%s\t%d rows\t%.1f min\n", b, n[b], s[b] / 60}' \
    "$OUT/rows.tsv" | sort > "$OUT/minutes.tsv"
  cat "$OUT/minutes.tsv"
  echo "rows $ROWS failed $FAILED stamps $same stopped ${1:-0}" > "$OUT/done"
  echo "[$(now)] batch $RUN done: $(cat "$OUT/done")$([ "${1:-0}" = 0 ] || echo ", stopped with $1")"
  if [ "${1:-0}" != 0 ]; then exit "$1"; fi
  [ $FAILED = 0 ]; exit $?
}
for blk in $BLOCKS; do
  echo "[$(now)] block $blk: seeds $(seeds_of $blk | tr '\n' ' '); packages $(pkgs_of $blk | tr '\n' ' ')"
  for seed in $(seeds_of $blk); do
    for p in $(pkgs_of $blk); do
      f=$PK/$p.pldn; [ -f "$f" ] || { echo "missing $f"; FAILED=$((FAILED + 1)); continue; }
      # shellcheck disable=SC2046
      case $blk in
        verdict) for st in 1 8; do row $blk "verdict-$p-s$st-seed$seed" "$seed" cost "$f" --steps $st $(frames_of $p); done ;;
        random) for st in 1 8; do row $blk "random-$p-s$st-seed$seed" "$seed" cost "$f" --steps $st --order random $(frames_of $p); done ;;
        floor) row $blk "floor-$p-s1-seed$seed" "$seed" cost "$f" --steps 1 --order random --every-step --no-memo $(frames_of $p) ;;
        threads) for st in 1 8; do row $blk "threads-$p-s$st-seed$seed" "$seed" threads "$f" --steps $st $(frames_of $p); done ;;
        open) row $blk "open-$p-seed$seed" "$seed" open "$f" --steps 1 --frames 0:1
              row $blk "sheet-$p-seed$seed" "$seed" sheet "$f" ;;
        reruns) for st in 1 8; do row $blk "reruns-$p-s$st-seed$seed" "$seed" reruns "$f" --steps $st; done ;;
        *) echo "batch: no block $blk"; finish 2 ;;
      esac
    done
  done
done
finish 0
