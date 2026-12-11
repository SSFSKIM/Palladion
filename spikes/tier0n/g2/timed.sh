#!/usr/bin/env bash
# G2's timed batch (the function as ruled: the 2^-10 grid, mul32, the split composite), launched by the lead in a
# window it requested. From the checkout root on the GPU host:
#   spikes/tier0n/g2/timed.sh <data dir> <out.jsonl>
# Holds the measurement lock for the whole batch (one tools/measure call). Every JSON line carries the uptime token,
# the commit, and the foreign-CPU column (foreign_cores: the CPU other processes used over the row, in cores;
# self_cores, ncpu, row_s). Other lines (the composite-only and reference rows' byte checks) go to stdout only.
# tier0n-g2 time (src/main.cpp): the CPU's part a frame (pack, record, submit, finish; one thread), upload bytes,
# GPU passes at a sustained clock (each frame submitted 20 times back to back, median of the second half; at batch 8
# each submission holds 8 copies), the pipelined rate (2 x batch slots in flight), dispatches, barriers, counts.
# Matrix (1080p and 4K each):
#   - full frames, RGBA8 only (every frame computed in full, reuse off), batch 1 and 8: the empty frame, W-math every
#     2nd frame, W-illus-flat every 6th, S-60k all;
#   - full frames with b_s (variant g2-bs), batch 1: W-math, W-illus-flat;
#   - the paint-only files' frame 1 in full (the composite-only rows' baseline), batch 1;
#   - the composite-only entry (compose: frame 0 in full writing kept coverage, then frame 1 composited from its
#     records with frame 1's paints, byte-checked against the model; the entry's GPU ms sustained 20 times), split and
#     tg, on W-math-paint, W-illus-flat-paint, S-60k-paint;
#   - reuse by reference (ref --back 1: W-illus-flat-move40 frame 1 with frame 0 pinned as R, byte-checked; its GPU
#     passes sustained), and frame 1 in full as its baseline.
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
start=$(date +%s)
echo "== timed.sh $(date -u +%H:%M:%SZ) commit $commit bin $(sha256sum "$bin" 2>/dev/null | cut -c1-16 || shasum -a 256 "$bin" | cut -c1-16)"
nvidia-smi --query-gpu=name,driver_version,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader || true
keep() {  # JSON lines to $out, every line to stdout; a failing command is reported and the batch goes on
  local rc=0 tmp
  tmp=$(mktemp)
  "$@" ${extra[@]+"${extra[@]}"} > "$tmp" 2>&1 || rc=$?
  grep '^{' "$tmp" >> "$out" || true
  cat "$tmp"
  rm -f "$tmp"
  (( rc == 0 )) || echo "== FAILED ($rc): $*"
}
run() {  # workload-label file frames batch [more options]
  local w="$1" f="$2" fr="$3" b="$4"; shift 4
  keep "$bin" time "$data/$f.pdl" --workload "$w" --scales 1,2 --frames "$fr" --batch "$b" --sustain 20 \
    --cpu-reps 5 --commit "$commit" --token "$token" "$@"
}
for b in 1 8; do
  run W-math-empty W-math 0 $b --empty --no-bs
  run W-math W-math every:2 $b --no-bs
  run W-illus-flat W-illus-flat every:6 $b --no-bs
  run S-60k S-60k all $b --no-bs
done
run W-math-bs W-math every:2 1
run W-illus-flat-bs W-illus-flat every:6 1
for w in W-math W-illus-flat S-60k; do
  run "$w-paint-f1" "$w-paint" 1 1 --no-bs
  for v in split tg; do
    keep "$bin" compose "$data/$w-paint.pdl" --workload "$w-paint" --ref 0 --frames 1 --scales 1,2 --compose $v \
      --sustain 20 --no-bs --commit "$commit" --token "$token"
  done
done
run W-illus-flat-move40-f1 W-illus-flat-move40 1 1 --no-bs
keep "$bin" ref "$data/W-illus-flat-move40.pdl" --workload W-illus-flat-move40 --back 1 --frames 0,1 --scales 1,2 \
  --sustain 20 --no-bs --commit "$commit" --token "$token"
echo "== timed.sh done $(date -u +%H:%M:%SZ), $(( $(date +%s) - start )) s, $(grep -c '^{' "$out") rows in $out"
