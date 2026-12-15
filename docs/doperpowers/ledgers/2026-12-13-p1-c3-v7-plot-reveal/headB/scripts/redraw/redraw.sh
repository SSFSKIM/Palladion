#!/bin/bash
# B2/B5 redraw (C3 V7 head B) at c96da96a5 against main 700b824ff, on palladion-cpu, as the f7a962182 job ran them
# (poles/post.sh: b2_frames.py, b5_poles.py per tree, trims_check.py), into new directories, then compared file by
# file with that job's out-post and out-b5 (compare_redraw.py). C3's window: starts only after the gate and the
# before tree's build (b11/before-build.done 0), below load 48, not after 15:25Z; at 15:35Z whatever still runs is
# stopped by its own pids (the stage's process and every process under it). Writes b11/redraw.done (10: skipped).
set -u
D=$HOME/c1/c3-v7-plot-reveal-b2
HD=$HOME/c1/c3-v7-plot-reveal TR=$HOME/c1/c3-v7-plot-reveal-before
HEAD_SHA=c96da96a54cdbc712b8f7a3adf12ad44c3a7cf3d TRUNK_SHA=700b824ff537f525c9d3dd54ca5cdf0a97d77de0
O=$D/out-post-redraw-c96da96 O5=$D/out-b5-redraw-c96da96
START_BY=$(date -u -d 2026-12-14T15:25:00Z +%s) END=$(date -u -d 2026-12-14T15:35:00Z +%s)
finish() { echo "$(date -u +%FT%TZ) redraw done $1"; echo "$1" > "$D/b11/redraw.done"; exit 0; }
descendants() { local c; for c in $(cat /proc/"$1"/task/*/children 2>/dev/null); do descendants "$c"; echo "$c"; done; }
[ "$(cat $D/b11/before-build.done 2>/dev/null)" = 0 ] || { echo "the before tree's build marker is not 0"; finish 6; }
[ "$(cat $HD/.pld-sync-commit)" = "$HEAD_SHA" ] && [ "$(cat $TR/.pld-sync-commit)" = "$TRUNK_SHA" ] || { echo "a tree is not at its sha"; finish 9; }
for t in $HD $TR; do for x in cpp/ir/pld-ir bin/pld-overlay-pdl bin/pld-tier0; do
  [ -x "$t/build/release/$x" ] || { echo "$t has no build/release/$x"; finish 8; }; done; done
[ ! -e "$O" ] && [ ! -e "$O5" ] || { echo "an output directory exists already"; finish 7; }
while :; do
  [ "$(date +%s)" -le "$START_BY" ] || { echo "$(date -u +%FT%TZ) past 15:25Z: skipped"; finish 10; }
  l=$(cut -d' ' -f1 /proc/loadavg)
  if awk "BEGIN{exit !($l<48)}"; then break; fi
  echo "$(date -u +%FT%TZ) load $l: waiting"; sleep 30
done
echo "$(date -u +%FT%TZ) redraw start-load $l head $HEAD_SHA trunk $TRUNK_SHA"
cd "$D" || finish 9
(
  nice -n 10 $HD/tools/env python3 b2_frames.py $TR $HD e6b_engine.json e6_release.json "$O" > "$D/redraw-b2.txt" 2>&1; e2=$?
  nice -n 10 $TR/tools/env python3 poles/b5_poles.py $TR trunk r8_release.json "$O5" > "$D/redraw-b5-trunk.txt" 2>&1; e5t=$?
  nice -n 10 $HD/tools/env python3 poles/b5_poles.py $HD head r8_release.json "$O5" > "$D/redraw-b5-head.txt" 2>&1; e5=$?
  nice -n 10 $HD/tools/env python3 poles/trims_check.py $TR/build/release/cpp/ir/pld-ir 0:241 "$O"/trunk/*.pldn "$O5"/trunk_*.pldn > "$D/redraw-trims.txt" 2>&1; et=$?
  nice -n 10 $HD/tools/env python3 poles/trims_check.py $HD/build/release/cpp/ir/pld-ir 0:241 "$O"/head/*.pldn "$O5"/head_*.pldn >> "$D/redraw-trims.txt" 2>&1; eh=$?
  echo "$(date -u +%FT%TZ) exits b2 $e2 b5 trunk $e5t head $e5 trims trunk $et head $eh"
  exit $((e2 | e5t | e5 | et | eh))
) &
rp=$!
while kill -0 "$rp" 2>/dev/null; do
  if [ "$(date +%s)" -ge "$END" ]; then
    pids="$(descendants "$rp") $rp"
    echo "$(date -u +%FT%TZ) 15:35Z: stopping pids $(echo $pids)"
    for p in $pids; do kill -TERM "$p" 2>/dev/null; done
    wait "$rp" 2>/dev/null; finish 124
  fi
  sleep 5
done
wait "$rp"; rr=$?
[ "$rr" = 0 ] || { echo "a stage failed ($rr)"; finish "$rr"; }
nice -n 10 $HD/tools/env python3 "$D/b11/compare_redraw.py" "$D/out-post" "$O" "$D/out-b5" "$O5" > "$D/redraw-compare.txt" 2>&1
ec=$?
nice -n 10 $HD/tools/env python3 "$D/b11/compare_sides.py" "$D/out-post" "$O" "$D/out-b5" "$O5" > "$D/redraw-sides.txt" 2>&1
es=$?
tail -3 "$D/redraw-compare.txt"; cat "$D/redraw-sides.txt"
# 0: every file byte-identical; 21: the head side identical, trunk or head-vs-trunk moved; 20: the head side moved
finish $([ "$ec" = 0 ] && echo 0 || { [ "$es" = 0 ] && echo 21 || echo 20; })
