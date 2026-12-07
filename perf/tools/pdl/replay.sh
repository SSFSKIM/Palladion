#!/usr/bin/env bash
# W-math through production Tier 0, timed (the gate's `tier0-replay`, C1 K5.b and FD16): CPU strip
# time, GPU time at a sustained clock and the pipelined rate, per mode and wide-tile width, at 1080p
# and 4K, at flattening tolerances 0.05 and 0.1 px, holding the machine's measurement lock and
# recording the load average (in each line), without the entity buffer and, for hybrid64, with it.
# Validation is off for timing. The capture is the
# owner's: only these figures leave the machine; nothing of it is written.
#   perf/tools/pdl/replay.sh <W-math.pdl> <out dir>   (from the checkout root, inside tools/env)
set -euo pipefail
pdl="${1:?usage: replay.sh <W-math.pdl> <out>}"
out="${2:?usage: replay.sh <W-math.pdl> <out>}"
bin=build/release/bin/pld-tier0-gpu
if [ "$(uname -s)" = Darwin ]; then lock=("$HOME/locks/measure"); else lock=(flock "$HOME/locks/measure"); fi
for scale in 1 2; do
  "${lock[@]}" "$bin" replay "$pdl" --scales "$scale" --tolerances 0.05,0.1 \
    --modes hybrid64,analytic,mask64 --widths 8,16,32,64 | tee -a "$out/replay.jsonl"
  # the same with FD5's entity buffer, which a render writes only on request
  "${lock[@]}" "$bin" replay "$pdl" --scales "$scale" --modes hybrid64 --widths 8,64 --entity | tee -a "$out/replay.jsonl"
done
