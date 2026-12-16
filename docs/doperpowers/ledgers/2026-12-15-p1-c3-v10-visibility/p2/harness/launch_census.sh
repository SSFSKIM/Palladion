#!/usr/bin/env bash
# Starts the census jobs one by one through start.sh, waiting (60 s) while it refuses (load, jobs).
H="$HOME/c1/c3-v10-admit/harness"
jobs=("small:s14 composed updater_calls:0:1" "sl0:scenelist:0:2" "sl1:scenelist:1:2" "om0:owners_manim:0:2" "om1:owners_manim:1:2"
      "gr0:grid:0:2" "gr1:grid:1:2" "au0:authoring:0:2" "au1:authoring:1:2" "or0:oracle:0:4" "or1:oracle:1:4" "or2:oracle:2:4" "or3:oracle:3:4")
for j in "${jobs[@]}"; do
  IFS=: read -r name pops shard n <<< "$j"
  until "$H/start.sh" "census-$name" -- bash "$H/census_job.sh" "$pops" "$shard" "$n"; do sleep 60; done
done
date -u +%FT%TZ > "$HOME/c1/c3-v10-admit/run/launch.done"
