#!/usr/bin/env bash
# all.sh: the hand cases' release record (pinned Manim), then three heads.sh drivers in parallel (pids recorded).
O="$HOME/c1/c3-v10-o12"
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/all.start"
while :; do
  [ "$(date -u +%H%M)" \> "${CUTOFF:-1425}" ] && { echo "cutoff before the release"; exit 9; }
  load=$(cut -d' ' -f1 /proc/loadavg); awk -v l="$load" 'BEGIN{exit !(l < 48)}' && break; sleep 20
done
{ date -u +%FT%TZ; echo "load $load"; } > "$O/run/hand-release2.start"
cd "$O/hand" && nice -n 10 env -i HOME="$HOME" PATH="$HOME/c1/c3-v10-suspension/.TinyTeX/bin/x86_64-linux:/usr/bin:/bin" \
  PYTHONHASHSEED=0 ADMIT_NO_WATCH=1 ORACLE_DIR="$HOME/c1/v10-admit/tests/parity/oracle" \
  "$HOME/c1/c3-v10-suspension/env/bin/python" -I "$O/harness/release_geo.py" --cases "$O/hand/cases.jsonl" \
  --out "$O/hand/release.jsonl.new" --workers 2
rc=$?; { date -u +%FT%TZ; echo "rc $rc load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/hand-release2.done"
mv "$O/hand/release.jsonl.new" "$O/hand/release.jsonl"; rm -rf "$O/hand/release"
python3 "$O/harness/split_release.py" "$O/hand/release.jsonl" "$O/hand/release"
i=0
for set in "main v5-silent-c v5-m1b v5-morph-after-write v5-remove-head" "v11-silent v11-forms v11-errors v11-diagnostics v11-3d" \
           "v12-transform v12-transform-gate v3-release-spans v3-scenelist-seam"; do
  i=$((i+1)); HEADS="$set" setsid nohup nice -n 10 "$O/heads.sh" > "$O/run/heads$i.log" 2>&1 < /dev/null &
  echo $! > "$O/run/heads$i.pid"; sleep 2
done
wait
{ date -u +%FT%TZ; echo "load $(cut -d' ' -f1 /proc/loadavg)"; } > "$O/run/all.done"
