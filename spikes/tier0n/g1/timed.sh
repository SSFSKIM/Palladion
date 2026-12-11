#!/usr/bin/env bash
# G1's timed batch on the L4 (Vulkan compute, production's strip function with native fp64): run by the lead in a
# window it requested. From the checkout root on the L4 (tools/on l4 --no-sync 'spikes/tier0n/g1/timed.sh <data> <out>'):
#   spikes/tier0n/g1/timed.sh <data dir> <out.jsonl>
# Holds the measurement lock for the whole batch (one tools/measure call); every line carries the uptime token (the
# kernel's boot id) and the commit. Prints BRIEF-COMMON's JSON lines (tier0n-g1 time, src/main.cpp): CPU stages
# (pack, key, upload, record, submit, finish), upload bytes, GPU stages at a sustained clock (each frame submitted 20
# times back to back, median of the second half; at batch 8 each submission holds 8 copies, so the per-pass split
# shows frames back to back in one command buffer), the pipelined rate (2 x batch slots in flight), device memory,
# dispatches and barriers per frame, the frame's counts and the bytes each pass writes.
# Matrix (variant g1-fp64-<class>):
#   geometry changed (the workloads as captured, every frame built in full): W-math 1080p and 4K (every 2nd frame),
#     W-illus-flat 1080p and 4K (every 6th), S-60k 1080p (all); resident at batch 1 and 8, per-frame at batch 1;
#   paint only and nothing changed: W-math-paint and W-illus-flat-paint 1080p and 4K, resident, batch 1 and 8;
#     geometry on the same files (every 4th frame), batch 1, for the three classes on the same frames.
#   the fixed per-frame floor: an empty frame (no draws) at 1080p and 4K, batch 1 and 8.
# G1_BIN overrides the binary (a dry run of a copy). G1_ARGS is passed to every run: `--rule fxp` times FXP's rule
# (variant g1-fxp-<class>); on the mini `--backend metal --rule fxp` (the same matrix through Metal).
set -euo pipefail
data="${1:?usage: timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed.sh <data dir> <out.jsonl>}"
if [[ "${G1_TIMED_INNER:-}" != 1 ]]; then
  G1_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out"
fi
bin=${G1_BIN:-build/release/bin/tier0n-g1}
if [[ -r /proc/sys/kernel/random/boot_id ]]; then token=$(cat /proc/sys/kernel/random/boot_id)
else token=$(sysctl -n kern.boottime | sed 's/[^0-9]*\([0-9]*\).*/boot-\1/'); fi
read -r -a extra <<< "${G1_ARGS:-}"
commit=$(cat .pld-sync-commit 2>/dev/null || echo unknown)
nvidia-smi --query-gpu=name,driver_version,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader >&2 || true
run() {  # workload scales frames regime class batch
  "$bin" time "$data/$1.pdl" --workload "$1" --scales "$2" --frames "$3" --regime "$4" --class "$5" --batch "$6" \
    --sustain 20 --cpu-reps 5 --commit "$commit" --token "$token" ${extra[@]+"${extra[@]}"} | tee -a "$out"
}
for b in 1 8; do
  "$bin" time "$data/W-math.pdl" --workload W-math-empty --scales 1,2 --frames 0 --empty --class geometry --batch $b \
    --sustain 20 --cpu-reps 5 --commit "$commit" --token "$token" ${extra[@]+"${extra[@]}"} | tee -a "$out"
  run W-math 1,2 every:2 resident geometry $b
  run W-illus-flat 1,2 every:6 resident geometry $b
  run S-60k 1 all resident geometry $b
done
run W-math 1,2 every:2 frame geometry 1
run W-illus-flat 1,2 every:6 frame geometry 1
run S-60k 1 all frame geometry 1
for w in W-math-paint W-illus-flat-paint; do
  run $w 1,2 every:4 resident geometry 1
  for b in 1 8; do
    run $w 1,2 all resident paint $b
    run $w 1,2 all resident none $b
  done
done
