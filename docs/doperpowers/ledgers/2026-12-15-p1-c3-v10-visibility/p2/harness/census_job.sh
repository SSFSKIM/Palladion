#!/usr/bin/env bash
# census_job.sh "POP[ POP...]" SHARD NSHARDS : runs census.py for each population in turn
# (inside tools/env, started by start.sh); output $W/census/POP.SHARD.jsonl and its .done
W="$HOME/c1/c3-v10-admit"
mkdir -p "$W/census"
for p in $1; do
  python3 "$W/harness/census.py" "$p" "$2" "$3" "$W/census/$p.$2.jsonl"
done
date -u +%FT%TZ > "$W/census/job-$(echo $1 | tr ' ' '_').$2.done"
