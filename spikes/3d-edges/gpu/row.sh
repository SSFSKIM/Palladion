#!/bin/bash
# row.sh DIR WIDTH HEIGHT FORMS FRAME [REPEATS]: one timed row of the bench under the machine's lock, with the GPU's clock and
# power meanwhile. DIR holds pld-edges-gpu, spv/ and solids/. From a checkout, inside tools/env:
#   tools/measure bash spikes/3d-edges/gpu/row.sh ~/3d-edges 1920 1080 4,8,16,4+quick3 classroom.90
# It waits up to 20 s for an idle GPU (at most 3% in each of four looks a quarter second apart), and the row is void (1) if the
# GPU is busy when it ends: the figures are the GPU's own time stamps, which a processor's test beside them doesn't move.
# What else ran is written with the row, and which idle processes held the GPU ("holding").
d=$1; load=$(cut -d' ' -f1 /proc/loadavg)
idle() { for k in 1 2 3 4; do [ "$(nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits)" -le 3 ] || return 1; sleep .25; done; }
holding() { nvidia-smi --query-compute-apps=name --format=csv,noheader | sed 's|.*/||' | sort | uniq -c | awk '{printf "%s%s x%s", n++ ? ", " : "", $2, $1}'; }
for i in 1 2 3 4 5 6 7 8; do idle && break; [ $i = 8 ] && exit 75; sleep 1.5; done
beside=$(ps -u "$USER" -o comm= | grep -E '^(pld|palladiond|clang|ninja|slangc|cc1)' | sort | uniq -c | awk '{printf "%s%s x%s", n++ ? ", " : "", $2, $1}'); held=$(holding)
nvidia-smi --query-gpu=clocks.gr,power.draw,temperature.gpu --format=csv,noheader,nounits --loop-ms=100 > /tmp/3d-edges-smi.$$ & smi=$!
forms=$4; [ -f "$d/forms" ] && forms=$(cat "$d/forms")  # a file there goes before what a waiting row was asked for
"$d/pld-edges-gpu" "$d/spv" "$2" "$3" "${6:-300}" "$forms" - "$d/solids/$5"; rc=$?
kill $smi
sort -t, -k2 -n /tmp/3d-edges-smi.$$ | awk -F, -v l="$load" -v b="$beside" -v h="$held" '$2 > 40 {c[++n]=$1; p[n]=$2} END {asort(c); asort(p); printf "{\"clock_mhz\":[%d,%d,%d],\"power_w\":[%.0f,%.0f],\"looks\":%d,\"load\":%s,\"beside\":\"%s\",\"holding\":\"%s\"}\n", c[1], c[int((n+1)/2)], c[n], p[int((n+1)/2)], p[n], n, l, b, h}'
rm -f /tmp/3d-edges-smi.$$
sleep 1; [ $rc = 0 ] && idle
