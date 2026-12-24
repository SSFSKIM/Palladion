#!/bin/bash
# row.sh DIR WIDTH HEIGHT FORMS FRAME [REPEATS]: one timed row of the bench under the machine's lock, with the GPU's clock and
# power meanwhile. DIR holds pld-edges-gpu, spv/ and solids/. From a checkout, inside tools/env:
#   tools/measure --quiet-gpu bash spikes/3d-edges/gpu/row.sh ~/3d-edges 1920 1080 4,8,16,4+clipt classroom.90
d=$1; load=$(cut -d' ' -f1 /proc/loadavg)
nvidia-smi --query-gpu=clocks.gr,power.draw,temperature.gpu --format=csv,noheader,nounits --loop-ms=100 > /tmp/3d-edges-smi.$$ & smi=$!
forms=$4; [ -f "$d/forms" ] && forms=$(cat "$d/forms")  # a file there goes before what a waiting row was asked for
"$d/pld-edges-gpu" "$d/spv" "$2" "$3" "${6:-300}" "$forms" - "$d/solids/$5"
kill $smi
sort -t, -k2 -n /tmp/3d-edges-smi.$$ | awk -F, -v l="$load" '$2 > 40 {c[++n]=$1; p[n]=$2} END {asort(c); asort(p); printf "{\"clock_mhz\":[%d,%d,%d],\"power_w\":[%.0f,%.0f],\"looks\":%d,\"load\":%s}\n", c[1], c[int((n+1)/2)], c[n], p[int((n+1)/2)], p[n], n, l}'
rm -f /tmp/3d-edges-smi.$$
