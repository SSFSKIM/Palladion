#!/usr/bin/env bash
# Spike C: frames per second as threads rise, with the prototype's workers built before the clock
# (a pool's), production beside it. From the checkout root inside tools/env: warm_threads.sh <outdir>
set -u
OUT=${1:-fv-out/warm}
mkdir -p "$OUT"
B=build/release/spikes/framevalues/pld-fv
P=fv-out/pk
N=$(nproc)
printf '{"start": "%s", "boot_id": "%s", "nproc": %s, "loadavg": "%s"}\n' "$(date -u +%FT%TZ)" \
  "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)" "$N" "$(cat /proc/loadavg)" > "$OUT/meta.json"
for s in vertex_form foundation_seams morph_algebra camera_grid w_math static_paths glyph_tiling_715_glyph; do
  x=""
  case $s in w_math) x="--frames 0:600";; static_paths) x="--frames 0:200";; glyph_tiling_715_glyph) x="--frames 0:120";; esac
  for st in 1 8; do
    echo "$s s$st before $(cat /proc/loadavg)" >> "$OUT/load.txt"
    $B cost $P/$s.pldn --steps $st --threads 1,2,4,8,16,$N --reps 3 --warm-workers $x > "$OUT/warm.$s.s$st.json" 2> "$OUT/warm.$s.s$st.err"
    rc=$?
    echo "$s s$st after $(cat /proc/loadavg) rc=$rc" >> "$OUT/load.txt"
  done
done
printf '{"end": "%s", "loadavg": "%s"}\n' "$(date -u +%FT%TZ)" "$(cat /proc/loadavg)" > "$OUT/end.json"
