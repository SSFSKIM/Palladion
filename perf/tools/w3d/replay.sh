#!/usr/bin/env bash
# FD16's rows for W-3d and f12 through the production frame pipeline (C1 K6.b), timed under the
# machine's measurement lock, validation off, the entity buffer on (the frames the agents look at).
# Each line of replay.jsonl carries its own load average; uptime.txt has `uptime` before and after
# each configuration, marks.txt perf/tools/mark.sh's line, and ps.txt the busiest processes beside it,
# all taken inside the lock. Each row
# takes the lock itself (tools/measure), so the script is not run under tools/measure.
#   Apple (the mini): S3 F2, derived synchronisation against oracle mode and 1 against 3 frames in
#   flight; F3/F4, tile against abuf_px_cs on W-3d and f12, time and Tier 1's device memory.
#   Linux (the L4): S3 F9, W-3d end to end at 1080p and 4K, 1 and 3 frames in flight, and oracle mode.
#   perf/tools/w3d/replay.sh <out dir> [frames]   (from the checkout root, inside tools/env)
set -euo pipefail
bin=build/release/bin/pld-w3d
# One row, run under the lock by the matrix below: the snapshots around the benchmark, uptime and the
# busiest processes (names and %cpu only), since tools/measure serialises only Palladion's timed runs
# and a row taken during another project's job shows in ps.txt.
if [ "${1:-}" = --row ]; then
  out="$2"; shift 2
  note() {
    echo "$1: $(uptime)" >> "$out/uptime.txt"
    # perf/tools/mark.sh's line beside it (on Linux the stolen ticks and the GPU's processes), inside the lock
    echo "$1: mark $(perf/tools/mark.sh)" >> "$out/marks.txt"
    { echo "== $1"; if [ "$(uname -s)" = Darwin ]; then ps -Ac -o comm,%cpu -r; else ps -Ao comm,%cpu --sort=-%cpu; fi | head -8 || true; } >> "$out/ps.txt"
  }
  note "before $*"
  "$bin" --entity "$@" | tee -a "$out/replay.jsonl"
  note "after $*"
  exit 0
fi
out="${1:?usage: replay.sh <out> [frames]}"
frames="${2:-60}"
if [ "$(uname -s)" = Darwin ]; then variants="abuf_px_cs tile"; else variants="abuf_px_cs"; fi
run() { tools/measure "$0" --row "$out" "$@"; }
mkdir -p "$out"
for v in $variants; do
  for size in 1080p 4k; do
    for slots in 1 3; do run --size "$size" --frames "$frames" --transparency "$v" --slots "$slots"; done
    run --size "$size" --frames "$frames" --transparency "$v" --sync oracle --slots 1
  done
  run --size 1080p --frames "$frames" --transparency "$v" --steps 1 --slots 3
  for slots in 1 3; do run --fixture f12 --frames "$frames" --transparency "$v" --slots "$slots"; done
done
