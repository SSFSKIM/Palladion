#!/bin/bash
# Builds s3enc (Metal 4 backend + renderer + the encode harness) with clang directly, so it builds the same way on a
# Mac without cmake (mini). Usage: build.sh <build_dir>    -> <build_dir>/s3enc
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
S3="$(cd "$HERE/../.." && pwd)"
OUT="${1:?build dir}"
mkdir -p "$OUT/obj"
FLAGS="-std=c++20 -O2 -ffp-contract=off -fno-fast-math -Wall -Wno-unused-function -Wno-missing-field-initializers -DS3_METAL=1 -I$S3 -I$S3/third_party"
objs=()
for src in "$S3"/rhi/rhi_common.cpp "$S3"/rhi/metal/rhi_mtl4.mm "$S3"/rhi/metal/manifest_mtl4.mm "$S3"/renderer/*.cpp "$S3"/renderer/metal/tile_step_mtl4.mm "$HERE"/vt_encoder.mm "$HERE"/s3enc.mm; do
  case "$src" in */draws_bench.cpp) continue;; esac   # the draw-recording benchmark belongs to the s3 binary
  o="$OUT/obj/$(basename "$src").o"
  objs+=("$o")
  # rebuild when the source or any header of the spike is newer than the object
  if [ ! -f "$o" ] || [ "$src" -nt "$o" ] || [ -n "$(find "$S3/rhi" "$S3/renderer" "$S3/app" "$HERE" -name '*.h' -newer "$o" | head -1)" ]; then
    case "$src" in *.mm) extra="-x objective-c++ -fobjc-arc";; *) extra="";; esac
    clang++ $FLAGS $extra -c "$src" -o "$o" &
  fi
done
wait
clang++ "${objs[@]}" -o "$OUT/s3enc" -framework Metal -framework Foundation -framework QuartzCore -framework CoreGraphics \
  -framework IOSurface -framework IOKit -framework CoreVideo -framework CoreMedia -framework VideoToolbox
echo "built $OUT/s3enc"
