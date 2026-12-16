#!/usr/bin/env bash
# Splits pick/jobs.jsonl into N shards and starts admit.py on each through start.sh (waiting while it refuses).
W="$HOME/c1/c3-v10-admit"; H="$W/harness"; N=${1:-10}
D="$W/${ADMIT_DIR:-admit}"; mkdir -p "$D"
awk -v n="$N" -v d="$D" '{print > (d "/jobs." (NR-1)%n ".jsonl")}' "$W/pick/jobs.jsonl"
for i in $(seq 0 $((N-1))); do
  until "$H/start.sh" "${ADMIT_DIR:-admit}-$i" -- python3 "$H/admit.py" "$D/jobs.$i.jsonl" "$D/out.$i.jsonl"; do sleep 60; done
done
date -u +%FT%TZ > "$W/run/launch_${ADMIT_DIR:-admit}.done"
