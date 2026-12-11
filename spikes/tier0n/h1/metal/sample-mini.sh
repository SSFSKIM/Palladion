#!/usr/bin/env bash
# Untimed magnitudes for planning (not results): a few frames of each workload through every h1mtl variant and
# production's Metal resolve, short sustained runs. spikes/tier0n/h1/metal/sample-mini.sh <data dir> <out.jsonl>
set -euo pipefail
data="$1"; out="$2"
bin=build/release/bin/h1mtl
prod=build/release/bin/pld-tier0-gpu
s=$(date +%s)
for w in ${SAMPLE_WORKLOADS:-W-math W-illus-flat}; do
  "$bin" replay "$data/$w.pdl" --workload "$w" --scales 1,2 --frames 0,12,24,36,48 --wides 8,64 --sustain 10 --samples 3 \
    --variants ${SAMPLE_VARIANTS:-tilebg,tile,tileb,tile2,frag,cs8,cs8b,y5,y5b,y5c} | tee -a "$out"
  "$prod" replay "$data/$w.pdl" --backend metal --modes hybrid64 --widths 8,64 --scales 1,2 --frames 0,12,24,36,48 \
    --sustain 10 --samples 3 | sed "s/^{/{\"variant\": \"production-metal\", \"workload\": \"$w\", /" | tee -a "$out"
done
"$bin" replay "$data/S-60k.pdl" --workload S-60k --scales 1 --frames 0,4 --wides 8,64 --sustain 10 --samples 2 \
  --variants ${SAMPLE_VARIANTS:-tilebg,tile,tileb,tile2,frag,cs8,cs8b,y5,y5b,y5c} | tee -a "$out"
"$prod" replay "$data/S-60k.pdl" --backend metal --modes hybrid64 --widths 8,64 --scales 1 --frames 0,4 --sustain 10 \
  --samples 2 | sed "s/^{/{\"variant\": \"production-metal\", \"workload\": \"S-60k\", /" | tee -a "$out"
echo "sample-mini: $(( $(date +%s) - s )) s"
