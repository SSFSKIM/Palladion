#!/bin/sh
# Compile the Slang shaders for one target: metal | spirv | wgsl. Output: build/sh-<target>/
set -e
T=${1:-metal}
SLANGC=${SLANGC:-slangc}
cd "$(dirname "$0")"
O=build/sh-$T; mkdir -p $O
ext=$T; [ $T = spirv ] && ext=spv
for v in "64 2" "64 4" "64 6" "64 8" "256 4" "256 6"; do
  set -- $v; mw=$(( $1 / 32 ))
  $SLANGC shaders/resolve.slang -entry resolve -stage compute -target $T -DMW=$mw -DKF=$2 -O3 -o $O/resolve_s$1_k$2.$ext
done
for n in 64 256; do $SLANGC shaders/resolve.slang -entry resolve -stage compute -target $T -DMW=$(( n / 32 )) -DSIMPLE=1 -O3 -o $O/resolve_simple_s$n.$ext; done
for e in down blur_h blur_v finish to_nv12; do $SLANGC shaders/filter.slang -entry $e -stage compute -target $T -O3 -o $O/$e.$ext; done
ls $O
