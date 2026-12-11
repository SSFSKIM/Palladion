#!/usr/bin/env bash
# The Metal strip resolve's timed batch on the mini, run by the lead in a window it requested:
#   tools/gate hold mac --timed --timeout 30 -- 'spikes/tier0n/h1/metal/timed-mini.sh ~/.local/share/tier0n/data <out.jsonl>'
# Holds the measurement lock for the whole batch (one tools/measure call); every line records the commit and the
# boot session (uptime token). Binaries: build/release/bin/h1mtl and production's build/release/bin/pld-tier0-gpu.
# What the verdict needs, per workload and size: the GPU time of production's strips resolved
#   tile   in tile memory by a tile shader, straight to the RGBA8 colour attachment (background in the same pass),
#          threads row-major; tileb: each SIMD group one 8 x 4 block; tile2: as tileb, split like production's
#          resolve into a simple dispatch (no fragment state) and a complex one, in one render pass;
#   frag   by a fragment shader over a full-screen triangle to the same attachment;
#   cs8b   by a compute kernel to an RGBA8 texture (8 x 4 blocks);
#   y5b    by a compute kernel to production's 16-byte record (H1's port, 8 x 4 blocks),
#   y5c    y5b then a composite kernel reading the records and writing the final colour (production's two-pass shape
#          for a 2D-only frame, with the least composite there can be),
# at wide-tile widths 8 and 64 (output identical at both), beside production's own Metal resolve (pld-tier0-gpu,
# hybrid64, the same widths); the pipelined rate with the CPU strip build; and the paint-only class (geometry reused,
# only paints copied) for the tile variant.
set -euo pipefail
data="${1:?usage: timed-mini.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed-mini.sh <data dir> <out.jsonl>}"
if [[ "${H1_TIMED_INNER:-}" != 1 ]]; then
  H1_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out"
fi
bin=build/release/bin/h1mtl
prod=build/release/bin/pld-tier0-gpu
token=$(sysctl -n kern.bootsessionuuid)
commit=$(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD 2>/dev/null || echo unknown)
run() {  # workload scales frames variants [extra]
  "$bin" replay "$data/$1.pdl" --workload "$1" --scales "$2" --frames "$3" --variants "$4" --wides 8,64 --threads 0 \
    --slots 3 --sustain 20 --samples 12 --commit "$commit" --token "$token" ${5:-} | tee -a "$out"
}
prod_run() {  # workload scales frames
  "$prod" replay "$data/$1.pdl" --backend metal --modes hybrid64 --widths 8,64 --scales "$2" --frames "$3" \
    --slots 3 --sustain 20 --samples 12 | sed "s/^{/{\"ws\": \"h1\", \"variant\": \"production-metal\", \"workload\": \"$1\", \"commit\": \"$commit\", \"uptime_token\": \"$token\", /" | tee -a "$out"
}
V=tile,tileb,tile2,frag,cs8b,y5b,y5c
run W-math 1,2 all $V
prod_run W-math 1,2 all
run W-illus-flat 1,2 every:2 $V
prod_run W-illus-flat 1,2 every:2
run S-60k 1 all $V
prod_run S-60k 1 all
run W-math-paint 1,2 all tile2 --reuse
run W-illus-flat-paint 1,2 every:2 tile2 --reuse
run S-60k-paint 1 all tile2 --reuse
