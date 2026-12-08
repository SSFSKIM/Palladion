#!/usr/bin/env bash
# FD16's rows for W-3d and f12 through the production frame pipeline (C1 K6.b), timed under the
# machine's measurement lock, validation off, the entity buffer on (the frames the agents look at).
# Each line of replay.jsonl carries its own load average; uptime.txt has `uptime` before and after
# each configuration. With PLD_W3D_LOCK_HELD=1 the caller holds the lock across the whole matrix
# (`lockf -k <the lock file below> env PLD_W3D_LOCK_HELD=1 perf/tools/w3d/replay.sh <out>` on macOS),
# so no other Palladion timed run starts between its rows.
#   Apple (the mini): S3 F2, derived synchronisation against oracle mode and 1 against 3 frames in
#   flight; F3/F4, tile against abuf_px_cs on W-3d and f12, time and Tier 1's device memory.
#   Linux (the L4): S3 F9, W-3d end to end at 1080p and 4K, 1 and 3 frames in flight, and oracle mode.
#   perf/tools/w3d/replay.sh <out dir> [frames]   (from the checkout root, inside tools/env)
set -euo pipefail
out="${1:?usage: replay.sh <out> [frames]}"
frames="${2:-60}"
bin=build/release/bin/pld-w3d
# macOS has no flock(1); lockf(1) takes the same flock(2) lock. On the mini this file serialises Palladion's timed runs
# there; the mini's other projects take their own locks, hence the load and uptime recorded beside every row.
darwin_lock="$HOME/locks/measure.lock"
if [ "$(uname -s)" = Darwin ]; then lock=(lockf -k -t 7200 "$darwin_lock"); variants="abuf_px_cs tile"; else lock=(flock "$HOME/locks/measure"); variants="abuf_px_cs"; fi
if [ "${PLD_W3D_LOCK_HELD:-0}" = 1 ]; then lock=(); fi
run() {
  echo "before $*: $(uptime)" >> "$out/uptime.txt"
  "${lock[@]}" "$bin" --entity "$@" | tee -a "$out/replay.jsonl"
  echo "after $*: $(uptime)" >> "$out/uptime.txt"
}
mkdir -p "$out"
for v in $variants; do
  for size in 1080p 4k; do
    for slots in 1 3; do run --size "$size" --frames "$frames" --transparency "$v" --slots "$slots"; done
    run --size "$size" --frames "$frames" --transparency "$v" --sync oracle --slots 1
  done
  run --size 1080p --frames "$frames" --transparency "$v" --steps 1 --slots 3
  for slots in 1 3; do run --fixture f12 --frames "$frames" --transparency "$v" --slots "$slots"; done
done
