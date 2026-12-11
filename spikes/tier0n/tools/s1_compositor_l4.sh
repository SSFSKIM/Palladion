#!/usr/bin/env bash
# The compositor's GPU cost on the L4 today, from S1's prototype (spike/s1 at 5197ba0 with --wide and --gpu-repeat, built outside the
# repository in ~/s1b on the L4; data in ~/s1/data): W-illus with its layers, filters, clips and gradients; the same without
# filters; and W-illus-flat (no layers, gradients as solids). hybrid64, 64-px wide tiles, 28 threads, GPU at a
# sustained clock (--gpu-repeat 10), 12 frames each, under one tools/measure call. Prints s1vk's JSON lines
# with a tag, then the uptime token and the commit.
#   tools/on l4 --no-sync 'spikes/tier0n/tools/s1_compositor_l4.sh ~/.local/share/tier0n/data'
set -euo pipefail
data="${1:?usage: s1_compositor_l4.sh <data dir holding W-illus-flat.pdl>}"
commit=$(git rev-parse --short HEAD 2>/dev/null || cat .pld-sync-commit)
token=$(cat /proc/sys/kernel/random/boot_id)
tools/measure bash -c '
  cd ~/s1b
  B="./proto/build/s1vk --shaders proto/build/sh-spirv --mode hybrid --samples 64 --kf 6 --wide 64 --threads 28 --gpu-repeat 10 --frames 0:12"
  for s in 1 2; do
    $B ~/s1/data/W-illus.pdl --scale $s | sed "s/^{/{\"tag\": \"W-illus\", /"
    $B ~/s1/data/W-illus.pdl --scale $s --no-filter | sed "s/^{/{\"tag\": \"W-illus-nofilter\", /"
    $B "'"$data"'/W-illus-flat.pdl" --scale $s | sed "s/^{/{\"tag\": \"W-illus-flat\", /"
  done'
echo "{\"uptime_token\": \"$token\", \"commit\": \"$commit\", \"load\": \"$(cut -d' ' -f1-3 /proc/loadavg)\"}"
