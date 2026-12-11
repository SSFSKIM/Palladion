#!/usr/bin/env bash
# Spike B's supplementary timed rows (run under tools/measure, from the checkout's root, after timed.sh): the all-on
# configuration with the target in device memory (on a discrete GPU, writing the frame straight into host-visible
# Readback memory slows the kernel: timed.sh's bufrb row), one or a few frames per list, and the same with no CPU
# delivery, so the GPU-consumer ceiling (an encoder reading the frame on the GPU) shows apart from the memcpy a CPU
# consumer pays.
#
#   tools/measure spikes/gpulayer/frame/timed_extra.sh <W-math.pdl> <out dir> [--dry]
set -euo pipefail
pdl="$1"; out="$2"; dry="${3:-}"
bin=build/release/bin/pgl-frames
mkdir -p "$out"; log="$out/rows.jsonl"
frames=(--repeat 5); [ "$dry" = --dry ] && frames=(--frames 0-1 --repeat 1)
if [ "$(uname)" = Darwin ]; then memgb=$(( $(sysctl -n hw.memsize) / 3 / 1073741824 )); tgt=buffer-readback; else memgb=14; tgt=buffer; fi
row() { local label="$1"; shift; "$bin" --label "$label" "$@" "${frames[@]}" --mem-gb "$memgb" >> "$log" || echo "{\"label\": \"$label\", \"failed\": $?}" >> "$log"; }
for s in 1 2; do
  base=(--pdl "$pdl" --scale "$s" --path layer --threads 0 --pool 1 --depth 2 --wait none --upload direct --binding root --target "$tgt")
  row "s$s.X.allon-p1" "${base[@]}" --pack 1 --delivery copy
  row "s$s.X.allon-p2" "${base[@]}" --pack 2 --delivery copy
  row "s$s.X.fused-p1" "${base[@]}" --pack 1 --fused --delivery copy
  row "s$s.X.fused-p1.nodelivery" "${base[@]}" --pack 1 --fused --delivery none
  row "s$s.X.nv12-fused-p1.nodelivery" "${base[@]}" --pack 1 --fused --output nv12 --delivery none
done
echo "timed_extra.sh: $(wc -l < "$log") lines in $log"
