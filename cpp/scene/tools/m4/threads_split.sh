#!/bin/sh
# N1's thread-scaling split (C12's writer, 2026-12-16; untimed), from the checkout root with the packages in .m4/pk:
# the slices' form, lane-local counters, 20 laps, and 20 laps with a scene per worker; 4 packages, 3 repeats, interleaved.
# Rows to .thr/runs, an index line each, .thr/done at the end; read with threads_split.py .thr/runs.
set -u
B=$(ls -d build/*/bin/pld-scene build/bin/pld-scene 2>/dev/null | head -1)
O=.thr/runs; mkdir -p $O; : > .thr/index
for rep in 1 2 3; do
  for pk in camera_grid morph_algebra vertex_form w_math; do
    for arm in "shared 1 shared" "local 1 shared" "local 20 shared" "local 20 per-worker"; do
      set -- $arm
      f=$O/$pk-c$1-l$2-o$3-r$rep.json
      nice -n 10 $B threads .m4/pk/$pk.pldn --steps 1 --threads 1,2,4,8,16 --counters $1 --laps $2 --open $3 > $f 2>$f.err
      echo "$pk $1 $2 $3 $rep rc=$? load=$(cut -d' ' -f1 /proc/loadavg)" >> .thr/index
    done
  done
done
echo "done $(date -u +%H:%M:%SZ) bin=$B" > .thr/done
