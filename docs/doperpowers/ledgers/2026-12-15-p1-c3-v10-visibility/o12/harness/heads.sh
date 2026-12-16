#!/usr/bin/env bash
# heads.sh: admit.py (no switch) and detail.py on the 15 cases at each head tree, one head at a time,
# each started by fg.sh (load < 48); waits for the load but starts nothing after the cutoff $CUTOFF (HH:MM UTC).
O="$HOME/c1/c3-v10-o12"; R="$HOME/c1/c3-v10-admit/control/release"
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/heads-${HEADS%% *}.start"
for h in ${HEADS:-main v5-silent-c v5-m1b v5-morph-after-write v5-remove-head v11-silent v11-forms v11-errors v11-diagnostics v11-3d v12-transform v12-transform-gate v3-release-spans v3-scenelist-seam}; do
  [ -s "$O/out/$h.jsonl.done" ] && continue
  while :; do
    [ "$(date -u +%H%M)" \> "${CUTOFF:-1425}" ] && { echo "cutoff before $h"; exit 9; }
    "$O/fg.sh" "$O/heads/$h" "admit-$h" -- bash -c "python3 $O/harness/admit.py $O/work/jobs.jsonl $O/out/$h.jsonl; mkdir -p $O/work/detail-$h; for c in 6 8 13 15 19 25 30 35 55 57 59 60 12 40 41; do python3 $O/harness/detail.py v1-\$c $R/v1-\$c.json > $O/work/detail-$h/v1-\$c.txt 2>&1; done; for c in \$(cat $O/hand/ids.txt); do python3 $O/harness/detail.py \$c $O/hand/release/\$c.json $O/hand/cases.jsonl > $O/work/detail-$h/\$c.txt 2>&1; done" > "$O/run/admit-$h.log" 2>&1
    rc=$?; [ $rc -eq 3 ] && { sleep 30; continue; }; break
  done
done
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/heads-${HEADS%% *}.done"
