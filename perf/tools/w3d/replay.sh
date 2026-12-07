#!/usr/bin/env bash
# FD16's rows for W-3d and f12 through the production frame pipeline (C1 K6.b), timed under the
# machine's measurement lock, validation off, the entity buffer on (the frames the agents look at).
# Each line of replay.jsonl carries its own load average.
#   Apple (the mini): S3 F2, derived synchronisation against oracle mode and 1 against 3 frames in
#   flight; F3/F4, tile against abuf_px_cs on W-3d and f12, time and Tier 1's device memory.
#   Linux (the L4): S3 F9, W-3d end to end at 1080p and 4K, 1 and 3 frames in flight, and oracle mode.
#   perf/tools/w3d/replay.sh <out dir> [frames]   (from the checkout root, inside tools/env)
set -euo pipefail
out="${1:?usage: replay.sh <out> [frames]}"
frames="${2:-60}"
bin=build/release/bin/pld-w3d
if [ "$(uname -s)" = Darwin ]; then lock=("$HOME/locks/measure"); variants="abuf_px_cs tile"; else lock=(flock "$HOME/locks/measure"); variants="abuf_px_cs"; fi
run() { "${lock[@]}" "$bin" --entity "$@" | tee -a "$out/replay.jsonl"; }
mkdir -p "$out"
for v in $variants; do
  for size in 1080p 4k; do
    for slots in 1 3; do run --size "$size" --frames "$frames" --transparency "$v" --slots "$slots"; done
    run --size "$size" --frames "$frames" --transparency "$v" --sync oracle --slots 1
  done
  run --size 1080p --frames "$frames" --transparency "$v" --steps 1 --slots 3
  run --fixture f12 --frames "$frames" --transparency "$v" --slots 3
done
