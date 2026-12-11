#!/usr/bin/env bash
# G1's timed batch on the L4 (Vulkan compute, production's strip function with native fp64): run by the lead in a
# window it requested. From the checkout root on the L4 (tools/on l4 --no-sync 'spikes/tier0n/g1/timed.sh <data> <out>'):
#   spikes/tier0n/g1/timed.sh <data dir> <out.jsonl>
# Holds the measurement lock for the whole batch (one tools/measure call); every line carries the uptime token (the
# kernel's boot id) and the commit. Prints BRIEF-COMMON's JSON lines (tier0n-g1 time, see src/main.cpp): CPU stages
# (pack, key, upload, record, submit, finish), upload bytes, GPU stages at a sustained clock (each frame submitted 20
# times back to back, median of the second half), the pipelined rate (2 x batch slots in flight).
# Matrix: geometry changed (the workloads as captured: every frame built in full) in the resident and per-frame
# regimes, batch 1 and 8; paint only and nothing changed on the *-paint workloads (resident, batch 1 and 8).
set -euo pipefail
data="${1:?usage: timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed.sh <data dir> <out.jsonl>}"
if [[ "${G1_TIMED_INNER:-}" != 1 ]]; then
  G1_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out"
fi
bin=build/release/bin/tier0n-g1
token=$(cat /proc/sys/kernel/random/boot_id)
commit=$(cat .pld-sync-commit 2>/dev/null || echo unknown)
nvidia-smi --query-gpu=name,driver_version,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader >&2 || true
run() {  # workload scales frames regime class batch
  "$bin" time "$data/$1.pdl" --workload "$1" --scales "$2" --frames "$3" --regime "$4" --class "$5" --batch "$6" \
    --sustain 20 --cpu-reps 5 --commit "$commit" --token "$token" | tee -a "$out"
}
for b in 1 8; do
  run W-math 1,2 all resident geometry $b
  run W-illus-flat 1,2 every:4 resident geometry $b
  run S-60k 1 all resident geometry $b
done
run W-math 1,2 all frame geometry 1
run W-illus-flat 1,2 every:4 frame geometry 1
run S-60k 1 all frame geometry 1
for b in 1 8; do
  for c in paint none; do
    run W-math-paint 1,2 all resident $c $b
    run W-illus-flat-paint 1,2 all resident $c $b
  done
done
