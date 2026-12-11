#!/usr/bin/env bash
# H1's timed batch on the L4 (Vulkan, ordered pixel interlock): run by the lead in a window it requested.
# From the checkout root on the L4, inside tools/env (tools/on l4 --no-sync 'spikes/tier0n/h1/timed.sh <data> <out>'):
#   spikes/tier0n/h1/timed.sh <data dir> <out.jsonl> [full|trim]
# trim (about one minute): W-math at 1080p and 4K, W-illus-flat at 1080p. full (default, about four minutes): also
# W-illus-flat at 4K, S-60k, and the three *-paint workloads with geometry reuse.
# Holds the measurement lock for the whole batch (one tools/measure call), records the uptime token (the kernel's
# boot id) and the commit in every line. Prints BRIEF-COMMON's JSON lines: CPU geometry and packing, upload bytes,
# GPU copy / row pass / finish at a sustained clock, pipelined rate, and H1's cost drivers.
# Classes: geometry changed (the workloads as captured), paint only (*-paint: the CPU geometry is reused, the GPU
# passes run in full: H1 keeps no coverage between frames).
set -euo pipefail
data="${1:?usage: timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed.sh <data dir> <out.jsonl>}"
set_="${3:-full}"
[[ "$set_" == full || "$set_" == trim ]] || { echo "timed.sh: the third argument is full or trim" >&2; exit 2; }
if [[ "${H1_TIMED_INNER:-}" != 1 ]]; then
  H1_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out" "$set_"
fi
bin=build/release/bin/h1vk
token=$(cat /proc/sys/kernel/random/boot_id)
commit=$(cat .pld-sync-commit 2>/dev/null || echo unknown)
nvidia-smi --query-gpu=name,driver_version,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader >&2 || true
run() {  # workload scales frames [extra]
  "$bin" replay "$data/$1.pdl" --workload "$1" --scales "$2" --frames "$3" --threads 0 --slots 3 --sustain 20 \
    --samples 12 --commit "$commit" --token "$token" ${4:-} | tee -a "$out"
}
run W-math 1,2 all
if [[ "$set_" == trim ]]; then
  run W-illus-flat 1 all
  exit 0
fi
run W-illus-flat 1,2 all
run S-60k 1 all
run W-math-paint 1,2 all --reuse
run W-illus-flat-paint 1,2 all --reuse
run S-60k-paint 1 all --reuse
