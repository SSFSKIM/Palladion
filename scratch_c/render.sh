#!/bin/bash
# Renders every supported example as the examples job does, small, niced, waiting for a load under 60.
# usage: render.sh <outdir>   (from a checkout's root, under tools/env)
set -u
B=$HOME/c1/c3-v3-pr-trunk/build/release
export PALLADION_DAEMON=$B/bin/palladiond PALLADION_TYPESET_TOOL=$B/bin/pld-measure PALLADION_PLD_IR=$B/cpp/ir/pld-ir
out=$1; mkdir -p "$out"
export PALLADION_RUNTIME_DIR=$out/rt PALLADION_CACHE_DIR=$out/cache; mkdir -p -m 700 "$PALLADION_RUNTIME_DIR"
grep -v '^#' examples/SUPPORTED | awk 'NF{print $1}' | while read n; do
  while [ "$(cut -d. -f1 /proc/loadavg)" -ge 60 ]; do sleep 20; done
  nice -n 19 python3 examples/$n/scene.py --all --preset preview --size 640x360 --out "$out/$n" > "$out/$n.log" 2>&1
  echo "$n exit $?"
done
