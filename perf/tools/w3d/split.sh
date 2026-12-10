#!/usr/bin/env bash
# The production frame's GPU time split per pass (C1 K6.d), on W-3d at 1080p, 1 and 8 shutter
# steps, for each transparency variant the machine has (Apple: abuf_px_cs and tile; Linux:
# abuf_px_cs), validation off, three frames in flight. A timestamp pair costs time (on Metal it also
# orders the queue: frame.h, FrameOptions::passes), so each configuration is run as separate arms,
# a few passes bracketed at a time, beside a reference arm with no timestamp at all; every per-pass
# figure is read against that arm's wall-clock rate. Arms, all with the entity buffer unless named:
#   ref          no timestamps: the wall-clock reference
#   frame        the frame's own pair only (FrameStats::gpu_ns)
#   tier0, step3d, composite    that pass alone, with the frame's pair
#   inner3d      the 3D step's own passes (abuf_px_cs: opaque, build, resolve; tile: tile, tile_depth)
#   all          every pass at once
#   view         composite alone under the formula view (test:reinhard-w4): the composite's time under
#                AgX less this is AgX's cost over the formula's (a few operations a pixel), not the
#                view's whole cost, which no arm isolates
#   noentity-ref, noentity-composite   without the entity buffer: its share
# Rounds interleave the arms, so drift in the machine's state spreads over all of them. Each row
# takes the measurement lock itself (tools/measure) and carries its load average; uptime.txt and
# ps.txt hold the machine's state around each row, taken inside the lock.
#   perf/tools/w3d/split.sh <out dir> [rounds] [sizes]   (from the checkout root, inside tools/env;
#   sizes: a space-separated list of pld-w3d --size values, default "1080p")
set -euo pipefail
bin=build/release/bin/pld-w3d
if [ "${1:-}" = --row ]; then
  out="$2"; label="$3"; shift 3
  note() {
    echo "$1: $(uptime)" >> "$out/uptime.txt"
    { echo "== $1"; if [ "$(uname -s)" = Darwin ]; then ps -Ac -o comm,%cpu -r; else ps -Ao comm,%cpu --sort=-%cpu; fi | head -8 || true; } >> "$out/ps.txt"
  }
  note "before $label"
  line=$("$bin" "$@")
  echo "{\"arm\": \"$label\", \"run\": $line}" | tee -a "$out/split.jsonl"
  note "after $label"
  exit 0
fi
out="${1:?usage: split.sh <out> [rounds] [sizes]}"
rounds="${2:-3}"
sizes="${3:-1080p}"
if [ "$(uname -s)" = Darwin ]; then variants="abuf_px_cs tile"; else variants="abuf_px_cs"; fi
mkdir -p "$out"
row() { tools/measure "$0" --row "$out" "$@"; }
for r in $(seq 1 "$rounds"); do
  for size in $sizes; do
    for steps in 1 8; do
      if [ "$steps" = 1 ]; then frames=60; else frames=24; fi
      for v in $variants; do
        if [ "$v" = tile ]; then inner=tile,tile_depth; else inner=opaque,build,resolve; fi
        base=(--size "$size" --steps "$steps" --frames "$frames" --transparency "$v" --slots 3)
        tag="r$r $size $steps $v"
        row "$tag ref" "${base[@]}" --entity --no-profile
        row "$tag frame" "${base[@]}" --entity
        row "$tag tier0" "${base[@]}" --entity --passes tier0
        row "$tag step3d" "${base[@]}" --entity --passes step3d
        row "$tag inner3d" "${base[@]}" --entity --passes "$inner"
        row "$tag composite" "${base[@]}" --entity --passes composite
        row "$tag all" "${base[@]}" --entity --passes all
        row "$tag view" "${base[@]}" --entity --passes composite --view test:reinhard-w4
        row "$tag noentity-ref" "${base[@]}" --no-profile
        row "$tag noentity-composite" "${base[@]}" --passes composite
      done
    done
  done
done
