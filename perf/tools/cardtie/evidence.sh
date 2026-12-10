#!/usr/bin/env bash
# K6.g's untimed evidence on one host, from the fix's checkout, against a base checkout built beside
# it: the card-depth and card GPU tests (the base's tilted-card test is expected to fail, and nothing
# else of the base's may), every frame of each package by both builds (renders.py), and W-3d's stored
# values by both builds (pld-w3d --hash) for each transparency variant given. Any other failure stops
# it. On macOS the frame test runs as ctest runs it (cpp/render/frame/CMakeLists.txt: Metal's
# validation, Metal backends only).
#   perf/tools/cardtie/evidence.sh OUT PKGDIR BASE_CHECKOUT "VARIANTS"   (inside tools/env)
set -euo pipefail
out="$1"; pkgs="$2"; base="$3"; variants="${4:-abuf_px_cs}"
rm -rf "$out" && mkdir -p "$out"  # no earlier run's files can pass for this one's
export PALLADION_REQUIRE_GPU=1
gpu_env=()
[ "$(uname)" = Darwin ] && gpu_env=(MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert PLD_FRAME_GPU_BACKENDS=metal)
build/release/cpp/render/tier1/pld_render_tier1_card_depth_gpu > "$out/card_depth_gpu.txt" 2>&1 || { echo "card_depth_gpu failed"; exit 1; }
for side in base fix; do
  d=.; [ "$side" = base ] && d="$base"
  if [ "$side" = fix ]; then
    (cd "$d" && env ${gpu_env[@]+"${gpu_env[@]}"} build/release/cpp/render/frame/pld_render_frame_gpu_test --gtest_filter='*Card*:*Slug*') > "$out/frame_gpu_$side.txt" 2>&1 \
      || { echo "frame_gpu_test (cards) failed on the fix"; exit 1; }
  else  # the base fails the tilted-card test and nothing else
    (cd "$d" && env ${gpu_env[@]+"${gpu_env[@]}"} build/release/cpp/render/frame/pld_render_frame_gpu_test --gtest_filter="*Card*:*Slug*${BASE_IS_FIXED:+:}${BASE_IS_FIXED:--*TheLayersOfATiltedCard*}") \
      > "$out/frame_gpu_$side.txt" 2>&1 || { echo "frame_gpu_test (cards) failed on the base"; exit 1; }
    [ -n "${BASE_IS_FIXED:-}" ] || ! (cd "$d" && env ${gpu_env[@]+"${gpu_env[@]}"} build/release/cpp/render/frame/pld_render_frame_gpu_test --gtest_filter='*TheLayersOfATiltedCard*') \
      > "$out/frame_gpu_${side}_tilted.txt" 2>&1 || { echo "the base passed the tilted-card test"; exit 1; }
  fi
  python3 perf/tools/cardtie/renders.py "$d" "$out/$side" \
    "$pkgs/foundation_seams.pldn:464,144,616,200:1220-1695" "$pkgs/foundation_seams-nb.pldn:464,144,616,200:1220-1695" \
    "$pkgs/turn.pldn:0,0,640,360" "$pkgs/turn-nb.pldn:0,0,640,360" \
    "$pkgs/expr_surface.pldn" "$pkgs/vertex_form.pldn" "$pkgs/circle_area.pldn"
  for v in $variants; do
    "$d/build/release/bin/pld-w3d" --frames 91 --steps 1 --transparency "$v" --no-profile --hash "$out/$side-w3d-s1-$v.jsonl" \
      --png-frames "$(seq -s, 0 90)" > /dev/null
    "$d/build/release/bin/pld-w3d" --frames 14 --steps 8 --transparency "$v" --no-profile --hash "$out/$side-w3d-s8-$v.jsonl" \
      --png-frames "$(seq -s, 0 13)" > /dev/null
    for f in layers:8 cards:8; do
      "$d/build/release/bin/pld-w3d" --flat "$f" --frames 2 --steps 1 --transparency "$v" --no-profile \
        --hash "$out/$side-flat-${f/:/}-$v.jsonl" --png-frames 0 > /dev/null
    done
  done
  echo "$side done"
done
