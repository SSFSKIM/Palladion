#!/usr/bin/env bash
# Private, serialized process CPU control inside tools/measure, not a benchmark row.
set -euo pipefail
: "${PALLADION_MEASURE_LOCK_FILE:?requires tools/measure}"
r=${PALLADION_RUNTIME_DIR:?dedicated staged input root}
exe=build/release/bin/pq-corpus
p=perf/c11/pq_incremental
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
guard() {
  read -r v rest </proc/loadavg
  echo "UTC=$(date -u +%T) load=$v"
  awk -v x="$v" 'BEGIN {exit (x>=48)}'
}
one() {
  local label=$1 shot=$2 h=$3 start=$4 n=$5
  local file="$r/$label.csv"
  local rev=() opts=()
  if [[ $label == flight ]]; then
    rev+=("$r/input/illustration-edit.pldn")
    opts+=(--pairs)
  fi
  guard
  test ! -e "$file"
  "$exe" "$h" commands "$start" "$n" "$r/input/$shot.pldn" "${rev[@]}" > "$file" </dev/null &
  local job=$!
  echo "$label pid=$job"
  wait "$job"
  guard
  python3 -I "$p/sum.py" "$file" "$start" "$n" --keys "$r/streams/$shot.jsonl.gz" "${opts[@]}" |
    tee "$r/$label.jsonl"
}
# Fixed cold starts. Negative, dense and localized controls; never select on timing.
one pan camera_pixels 1080 0 180
one parallax illustration 1080 150 36
one flight illustration 1080 174 18
one wide vertex_form 2160 0 522
one waves standing_wave 1080 672 192
one rings physics 1080 690 192
one math mvt 1080 1024 256
one motion projectile 1080 1200 256
one writes recap 1080 720 256
