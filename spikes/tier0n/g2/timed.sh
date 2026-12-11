#!/usr/bin/env bash
# G2's timed batch (run by the lead in a window it requested). From the checkout root on the GPU host:
#   spikes/tier0n/g2/timed.sh <data dir> <out.jsonl>
# Holds the measurement lock for the whole batch (one tools/measure call); every line carries the uptime token and
# the commit. tier0n-g2 time's JSON lines (src/main.cpp): the CPU's part a frame (pack, record, submit, finish; one
# thread), upload bytes, GPU passes at a sustained clock (each frame submitted 20 times back to back, median of the
# second half; at batch 8 each submission holds 8 copies), the pipelined rate (2 x batch slots in flight),
# dispatches and barriers a frame, counts and the bytes each pass writes.
# Matrix (2D form, RGBA8 only unless marked):
#   - the floor: the empty frame, 1080p and 4K, batch 1 and 8;
#   - geometry class (every frame computed in full, reuse off): W-math every 2nd frame, W-illus-flat every 6th,
#     S-60k all, 1080p and 4K, batch 1 and 8;
#   - with reuse on (--sequence: the frames in order, each after its predecessor, keyed tiles kept), 1080p and 4K,
#     batch 1: the paint class (*-paint, all frames), the none class (frame 0 repeated 8 times), the move class
#     (*-move, all frames);
#   - b_s written as halves (variant g2-bs): W-math and W-illus-flat, geometry, 1080p and 4K, batch 1.
# G2_BIN overrides the binary; G2_ARGS is passed to every run (`--backend metal` on the mini).
set -euo pipefail
data="${1:?usage: timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed.sh <data dir> <out.jsonl>}"
if [[ "${G2_TIMED_INNER:-}" != 1 ]]; then
  G2_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out"
fi
bin=${G2_BIN:-build/release/bin/tier0n-g2}
if [[ -r /proc/sys/kernel/random/boot_id ]]; then token=$(cat /proc/sys/kernel/random/boot_id)
else token=$(sysctl -n kern.boottime | sed 's/[^0-9]*\([0-9]*\).*/boot-\1/'); fi
read -r -a extra <<< "${G2_ARGS:-}"
commit=$(cat .pld-sync-commit 2>/dev/null || echo unknown)
nvidia-smi --query-gpu=name,driver_version,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader >&2 || true
run() {  # workload-label file scales frames batch [more options]
  local w="$1" f="$2" s="$3" fr="$4" b="$5"; shift 5
  "$bin" time "$data/$f.pdl" --workload "$w" --scales "$s" --frames "$fr" --batch "$b" --sustain 20 \
    --cpu-reps 5 --commit "$commit" --token "$token" "$@" ${extra[@]+"${extra[@]}"} | tee -a "$out"
}
for b in 1 8; do
  run W-math-empty W-math 1,2 0 $b --empty --no-bs
  run W-math W-math 1,2 every:2 $b --no-bs
  run W-illus-flat W-illus-flat 1,2 every:6 $b --no-bs
  run S-60k S-60k 1,2 all $b --no-bs
done
for w in W-math W-illus-flat S-60k; do
  run "$w-paint-seq" "$w-paint" 1,2 all 1 --no-bs --sequence
  run "$w-none-seq" "$w" 1,2 0,0,0,0,0,0,0,0 1 --no-bs --sequence
  run "$w-move-seq" "$w-move" 1,2 all 1 --no-bs --sequence
done
run W-math-bs W-math 1,2 every:2 1
run W-illus-flat-bs W-illus-flat 1,2 every:6 1
