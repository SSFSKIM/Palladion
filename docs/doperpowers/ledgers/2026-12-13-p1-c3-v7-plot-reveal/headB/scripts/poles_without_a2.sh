#!/bin/bash
# C3 V7 head B: B2's pole cases and B5's composite frames on the head before A2 (cd03eaeab's build, the ablation)
# and on trunk 7444e3931. Starts only once the one-minute load reads below 60 (reread every 30 s); writes pre.done.
# Host layout: b2_frames.py, b2_wires.py and the readings in ~/c1/c3-v7-plot-reveal-b2, b5_poles.py under its poles/.
set -u
D=$HOME/c1/c3-v7-plot-reveal-b2
TR=$HOME/c1/c3-v7-sampled-lift
HD=$HOME/c1/c3-v7-plot-reveal
cd "$D" || exit 1
[ "$(cat $HD/.pld-sync-commit)" = cd03eaeab9853fcd9f715ae5edfc8a66c2071a98 ] || { echo "head tree moved"; echo 9 > pre.done; exit 1; }
[ "$(cat $TR/.pld-sync-commit)" = 7444e3931313cf4c2de9d16554cd5b2970facf85 ] || { echo "trunk tree moved"; echo 9 > pre.done; exit 1; }
while :; do
  l=$(cut -d' ' -f1 /proc/loadavg)
  if awk "BEGIN{exit !($l<60)}"; then break; fi
  echo "$(date -u +%FT%TZ) load $l: waiting"
  sleep 30
done
echo "$(date -u +%FT%TZ) start-load $l"
nice -n 10 $HD/tools/env python3 b2_frames.py $TR $HD e6b_engine.json e6_release.json out-pre tan_breaks tan_traced_only inv_break
e1=$?
nice -n 10 $TR/tools/env python3 poles/b5_poles.py $TR trunk r8_release.json out-b5
e2=$?
nice -n 10 $HD/tools/env python3 poles/b5_poles.py $HD head-pre r8_release.json out-b5
e3=$?
echo "$(date -u +%FT%TZ) exits $e1 $e2 $e3"
echo $((e1 | e2 | e3)) > pre.done
