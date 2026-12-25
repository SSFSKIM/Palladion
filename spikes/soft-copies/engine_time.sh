#!/bin/bash
# engine_time.sh SIZE CASE...: on palladion-l4, under ~/locks/measure: ms a frame of today's engine, `palladion master` over the 24 frames, which each draw one shutter anew, without the frame cache.
# One daemon for all; 12 s of work before the first row is read, since the driver compiles busy kernels again while they run; three runs a row, each of a film that this daemon hasn't drawn (engine_build.sh); the first may still load, so the last two count.
cd "$(dirname "$0")"; S=$1; shift; E=~/c1/c12-soft-copies; export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_DAEMON_IDLE_EXIT=20 PALLADION_CACHE_DIR=$PWD/rt/cache; mkdir -p -m700 rt
one() { timeout 100 $E/tools/env $E/build/release/bin/palladion master pk/$1/*.pldn --preset master-1080p --size $S $2 --out rt/o.mp4 --no-cache --json > rt/out 2>&1; }
ms() { python3 -c 'import re,sys; t=open("rt/out").read(); m=re.search(r"\"job_seconds\": ([0-9.]+)", t); print(round(float(m[1])*1000/24, 2) if m else "refused")'; }
t=$SECONDS; while [ $((SECONDS - t)) -lt 12 ]; do one $1-0 ""; one $1-20 "--shutter-steps 1"; done
for p in "$@"; do for how in "--shutter-steps 1" "" ; do r=""; for d in 20 23 26; do one $p-$d "$how" || { r="refused: $(grep -v '^ *$' rt/out | tail -2 | tr '\n' ' ' | cut -c1-420)"; break; }; r="$r $(ms)"; done
printf '%-18s %-10s %s   [%s]\n' "$p" "$([ -z "$how" ] && echo blurred || echo sharp)" "$r" "$(nvidia-smi --query-gpu=clocks.sm,power.draw --format=csv,noheader)"; done; done
