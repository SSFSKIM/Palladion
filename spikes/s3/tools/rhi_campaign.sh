#!/bin/bash
# rhi-caps timed campaign on one machine. Run from the directory holding the s3 build and shaders.
#   rhi_campaign.sh <s3 binary> <backend> <shader dir> <w3d.bin> <stats dir> <block>...
# Blocks: sync1 (barriers, 1080p 1 step), sync8 (1080p 8 steps), coarse (barriers, per-submission timestamps),
#         fif1 (frames in flight and queues, 1080p 1 step), fif8 (8 steps).
# $LOCK: lock prefix; $SYNCS: sync variants to compare (default "full derived", Metal "full derived fences").
BIN=$1; BACKEND=$2; SHADERS=$3; LIST=$4; OUT=$5; shift 5
HERE="$(cd "$(dirname "$0")" && pwd)"
SYNCS=${SYNCS:-full derived}
T="$HERE/rhi_timing.sh"
mkdir -p $OUT
variants() { local v=""; for s in $SYNCS; do v="$v|--sync $s $1"; done; echo "${v#|}"; }
for b in "$@"; do
  case $b in
    sync1)  $T $BIN $BACKEND $SHADERS $LIST $OUT/sync1.jsonl peel,abufpix,abuf "$(variants)" --frames 0:12:10 --repeat 4 --no-hash ;;
    sync8)  $T $BIN $BACKEND $SHADERS $LIST $OUT/sync8.jsonl peel,abufpix,abuf "$(variants)" --steps 8 --frames 5:6:20 --repeat 3 --no-hash ;;
    coarse) $T $BIN $BACKEND $SHADERS $LIST $OUT/coarse.jsonl peel,abufpix,abuf "$(variants --coarse-timing)" --frames 0:12:10 --repeat 4 --no-hash ;;
    fif1)   $T $BIN $BACKEND $SHADERS $LIST $OUT/fif1.jsonl abufpix,abuf,peel "--sync full|--sync full --no-gpu-timing|--sync derived --no-gpu-timing --inflight 1|--sync derived --no-gpu-timing --inflight 2|--sync derived --no-gpu-timing --inflight 3|--sync derived --no-gpu-timing --inflight 3 --copy-queue|--sync derived --no-gpu-timing --inflight 3 --async-compute|--sync derived --no-gpu-timing --inflight 3 --copy-queue --async-compute" --frames 0:12:10 --repeat 4 --no-hash ;;
    fif8)   $T $BIN $BACKEND $SHADERS $LIST $OUT/fif8.jsonl abufpix,abuf "--sync full|--sync derived --no-gpu-timing --inflight 1|--sync derived --no-gpu-timing --inflight 3|--sync derived --no-gpu-timing --inflight 3 --copy-queue|--sync derived --no-gpu-timing --inflight 3 --async-compute|--sync derived --no-gpu-timing --inflight 3 --copy-queue --async-compute" --steps 8 --frames 0:24:5 --repeat 2 --no-hash ;;
  esac
done
