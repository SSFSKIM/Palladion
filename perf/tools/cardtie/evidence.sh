#!/usr/bin/env bash
# K6.g's untimed evidence on one host, from the fix's checkout, against a base checkout built beside
# it: the card-depth and card GPU tests (the base's tilted-card test is expected to fail), every frame
# of each package by both builds (renders.py), and W-3d's stored values by both builds (pld-w3d --hash)
# for each transparency variant given.
#   perf/tools/cardtie/evidence.sh OUT PKGDIR BASE_CHECKOUT "VARIANTS"   (inside tools/env)
set -uo pipefail
out="$1"; pkgs="$2"; base="$3"; variants="${4:-abuf_px_cs}"
mkdir -p "$out"
export PALLADION_REQUIRE_GPU=1
build/release/cpp/render/tier1/pld_render_tier1_card_depth_gpu > "$out/card_depth_gpu.txt" 2>&1; echo "card_depth_gpu exit $?"
for side in base fix; do
  d=.; [ "$side" = base ] && d="$base"
  (cd "$d" && build/release/cpp/render/frame/pld_render_frame_gpu_test --gtest_filter='*Card*:*Slug*') > "$out/frame_gpu_$side.txt" 2>&1
  echo "frame_gpu_test (cards) $side exit $?"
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
