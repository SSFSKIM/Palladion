#!/bin/bash
# The whole study on one card, with the clocks and the power beside it. Run it under tools/measure --hold-clocks.
cd "$(dirname "$0")"; L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk*/ | head -1)
export LD_LIBRARY_PATH=$(dirname "$(find "$L/lib" -name libvulkan.so.1 | head -1)")
nvidia-smi --query-gpu=timestamp,clocks.gr,clocks.mem,power.draw,temperature.gpu,clocks_event_reasons.active --format=csv,noheader -lms 500 > clocks.log 2>&1 & n=$!
nvidia-smi pmon -s u -d 2 -o T > others.log 2>&1 & m=$!  # who else is on the card: a slice of theirs is 1.25 ms in a row of ours
uptime; timeout 330 ./dense twice=1 more=2 warm=14 ${@:-forms counts which mixed parts sizes orders deform deform-storm unfold steady}; echo "exit $?"
kill $n $m; awk '$1 !~ /#/ && $3 != "-" {print $3, $NF}' others.log | sort | uniq -c; awk -F, '{c[$2]++} END {for (k in c) print c[k], "samples at", k}' clocks.log | sort -rn | head -8
