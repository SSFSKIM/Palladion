#!/usr/bin/env bash
# Spike C's correctness matrix (not timed): every scene in every verify mode, and the edit pairs.
# From the checkout root inside tools/env: spikes/framevalues/tools/verify_all.sh <outdir>
# Writes one JSON summary per run; exit codes go to <outdir>/rc.txt (0 = every frame byte-identical,
# no class merged; 2 = a difference).
set -u
OUT=${1:-fv-out/verify}
mkdir -p "$OUT"
B=build/release/spikes/framevalues/pld-fv
P=fv-out/pk
run() { local name=$1; shift; "$@" > "$OUT/$name.json" 2> "$OUT/$name.err"; echo "$name rc=$?" >> "$OUT/rc.txt"; }
SCENES="circle_area vertex_form expr_surface foundation_seams morph_algebra camera_grid w_math static_paths glyph_tiling_715_glyph glyph_tiling_7143_glyph foundation_seams_plot vertex_form_late"
for s in $SCENES; do
  x=""
  case $s in glyph_tiling_715_glyph) x="--frames 0:120";; glyph_tiling_7143_glyph) x="--frames 0:24";; esac
  run "verify.$s.s1" $B verify $P/$s.pldn --steps 1 $x
  run "verify.$s.s8.t4.cap1" $B verify $P/$s.pldn --steps 8 --threads 4 --memo-cap 1 $x
  run "verify.$s.s1.shuffle" $B verify $P/$s.pldn --steps 1 --shuffle $x
  run "verify.$s.s8.random" $B verify $P/$s.pldn --steps 8 --random $x
  run "verify.$s.s1.alldyn.t3" $B verify $P/$s.pldn --steps 1 --all-dynamic --threads 3 $x
  run "verify.$s.s1.paged.noshortcut" $B verify $P/$s.pldn --steps 1 --paged-key --no-shortcut $x
done
V=vertex_form; F=foundation_seams
for e in colour move wait late z12; do run "edit.${V}_$e" $B edit $P/${V}_base.pldn $P/${V}_$e.pldn; done
run "edit.${V}_z12_z1020" $B edit $P/${V}_z12.pldn $P/${V}_z1020.pldn
run "edit.${F}_plot" $B edit $P/${F}_base.pldn $P/${F}_plot.pldn
run "edit.${V}_colour.s8" $B edit $P/${V}_base.pldn $P/${V}_colour.pldn --steps 8
