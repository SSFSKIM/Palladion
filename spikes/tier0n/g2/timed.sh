#!/usr/bin/env bash
# G2's timed batch (run by the lead in a window it requested). From the checkout root on the GPU host:
#   spikes/tier0n/g2/timed.sh <data dir> <out.jsonl>
# Holds the measurement lock for the whole batch (one tools/measure call); every line carries the uptime token and
# the commit. tier0n-g2 time's JSON lines (src/main.cpp): the CPU's part a frame (pack, record, submit, finish; one
# thread), upload bytes, GPU passes at a sustained clock (each frame submitted 20 times back to back, median of the
# second half; at batch 8 each submission holds 8 copies), the pipelined rate (2 x batch slots in flight),
# dispatches and barriers a frame, counts and the bytes each pass writes.
# Matrix: the 2D form (RGBA8 only, variant g2): the empty frame (the floor), W-math 1080p and 4K (every 2nd frame),
# W-illus-flat 1080p and 4K (every 6th), S-60k 1080p (all), at batch 1 and 8; the *-move files (every 4th) at batch 1;
# then W-math and W-illus-flat with b_s written as halves (variant g2-bs), batch 1.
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
run() {  # workload scales frames batch [more options]
  local w="$1" s="$2" f="$3" b="$4"; shift 4
  "$bin" time "$data/${w%-empty}.pdl" --workload "$w" --scales "$s" --frames "$f" --batch "$b" --sustain 20 \
    --cpu-reps 5 --commit "$commit" --token "$token" "$@" ${extra[@]+"${extra[@]}"} | tee -a "$out"
}
for b in 1 8; do
  run W-math-empty 1,2 0 $b --empty --no-bs
  run W-math 1,2 every:2 $b --no-bs
  run W-illus-flat 1,2 every:6 $b --no-bs
  run S-60k 1 all $b --no-bs
done
for w in W-math-move W-illus-flat-move S-60k-move; do run $w 1 every:4 1 --no-bs; done
run W-math 1,2 every:2 1
run W-illus-flat 1,2 every:6 1
