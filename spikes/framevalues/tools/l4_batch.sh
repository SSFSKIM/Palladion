#!/usr/bin/env bash
# Spike C's timed batch on one machine's CPU (the L4's for the report), from the checkout root inside
# tools/env, under the measurement lock: tools/measure spikes/framevalues/tools/l4_batch.sh <outdir>
# Needs build/release/spikes/framevalues/pld-fv and the packages in fv-out/pk/. Writes one JSON per
# row into <outdir>, the load average before and after each row into <outdir>/load.txt, and the
# boot id (the uptime token) into <outdir>/meta.json.
set -u
OUT=${1:-fv-out/l4}
mkdir -p "$OUT"
B=build/release/spikes/framevalues/pld-fv
P=fv-out/pk
N=$(nproc)
THREADS="1,2,4,8,16,$N"
printf '{"start": "%s", "boot_id": "%s", "nproc": %s, "loadavg": "%s"}\n' "$(date -u +%FT%TZ)" \
  "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)" "$N" "$(cat /proc/loadavg)" > "$OUT/meta.json"
row() {  # row <name> <command...>
  local name=$1; shift
  echo "$name before $(cat /proc/loadavg)" >> "$OUT/load.txt"
  "$@" > "$OUT/$name.json" 2> "$OUT/$name.err"
  local rc=$?
  echo "$name after $(cat /proc/loadavg) rc=$rc" >> "$OUT/load.txt"
}
SCENES="circle_area vertex_form expr_surface foundation_seams morph_algebra camera_grid w_math static_paths glyph_tiling_715_glyph glyph_tiling_7143_glyph"
for s in $SCENES; do
  x=""
  case $s in w_math) x="--frames 0:600";; static_paths) x="--frames 0:200";; glyph_tiling_715_glyph) x="--frames 0:120";; glyph_tiling_7143_glyph) x="--frames 0:24";; esac
  for st in 1 8; do
    row "cost.$s.s$st" $B cost $P/$s.pldn --steps $st --threads $THREADS --reps 3 $x
    row "cost-random.$s.s$st" $B cost $P/$s.pldn --steps $st --threads 1 --reps 3 --random --no-prod $x
  done
  # One step, one thread, the prototype only: the paged key, no static-frame shortcut, and the floor
  # (every step and record made every frame, no memo, random access).
  row "cost-paged.$s.s1" $B cost $P/$s.pldn --steps 1 --threads 1 --reps 3 --paged-key --no-prod $x
  row "cost-noshortcut.$s.s1" $B cost $P/$s.pldn --steps 1 --threads 1 --reps 3 --no-shortcut --no-prod $x
  row "cost-floor.$s.s1" $B cost $P/$s.pldn --steps 1 --threads 1 --reps 3 --all-dynamic --random --no-memo --no-shortcut --no-prod $x
  row "sheet.$s" $B sheet $P/$s.pldn --reps 5
done
printf '{"end": "%s", "loadavg": "%s"}\n' "$(date -u +%FT%TZ)" "$(cat /proc/loadavg)" > "$OUT/end.json"
