#!/bin/bash
# What takes the stall of rays over clusters apart (docs/doperpowers/ledgers/2026-12-25-dense-shapes.md, "Built, not in use").
# Apply stall.patch, build pld_render_rays_gpu_test, copy it here as rays-exp and run this ALONE on the card: a variant that
# stalls ends after 20 s by the watchdog. CLV's letters are the patch's switches. Some 6 minutes if all of them stall.
export PALLADION_GPU_EXECUTOR=vulkan PALLADION_REQUIRE_GPU=1 PALLADION_MARKS=1 CLONE=1; ulimit -c 0
[ -z "$VK_LAYER_PATH" ] && export VK_ADD_LAYER_PATH=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/share/vulkan/explicit_layer.d | head -1)
export VK_LOADER_LAYERS_DISABLE="~implicit~"; date -u; nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
r() { # steps, fast, variants, words, rays, mask
  s=$(date +%s%N); CLN=${5:-200000} CLMASK=${6:-255} CLS=$1 CLF=$2 CLV=$3 timeout 40 ./rays-exp --gtest_filter='*Dense*' > v.txt 2>&1; c=$?
  echo "## steps $1 fast $2 '$3' rays ${5:-200000} mask ${6:-255}, $4: rc $c, $(( ($(date +%s%N) - s) / 1000000 )) ms; $(grep -o '; [0-9]* find something else in clusters' v.txt | tr '\n' ' ') $(grep -o 'number [0-9]*, .*' v.txt | head -1) $(grep -c 'VUID\|rror' v.txt)"
  grep '^\[clv\]' v.txt | sort -u | cut -c1-420 | head -${7:-2}; [ $c = 0 ] || grep "ailure\|VUID" -A3 v.txt | head -8 | cut -c1-300
}
r 8 .1 P "addresses and sizes, no rays" 0 255 14
r 8 .1 Z "as it is"
r 8 .1 I "refitted, no clusters"
r 8 .1 B "each structure by its own call"
r 8 .1 Z "one moment" 200000 1
r 8 .1 Z "one moment" 200000 128
r 8 .1 Z "one ray" 1
r 2 .1 Z "two steps"
r 4 .1 Z "four steps"
r 8 .1 E "every barrier full"
r 8 .1 F "four times the room"
r 8 .1 C "structures not built fast"
r 8 .1 D "clusters not filled fast"
r 8 .1 H "clusters in their order"
r 8 0 Z "nothing moves"
r 1 .1 Z "one step"
