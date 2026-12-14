#!/usr/bin/env bash
# The n4-2d job (C12 N4's 2D nodes): run from the checkout root, inside tools/env.
#   cpp/render/overlay2d/check.sh <artifacts> [cpu]
# 1. The CPU part, on every host: every supported scene built into a package (the daemon's build job: no GPU) and the
#    adapter's strips compared with today's on every frame, under 1 and 8 shutter steps, at every wide-tile width (D4).
# 2. The GPU part (mac, l4; not with `cpu`): pld-overlay2d-check through the battery, one validated process per
#    executor of the host, over the same packages (D13a, the forced cut, the poison test, the negative controls).
# Packages stay in a scratch directory removed at exit; the artifacts are the logs.
set -euo pipefail
out=${1:?missing artifact directory}
mode=${2:-gpu}
bin=build/release/bin
for exe in "$bin/pld-overlay2d-strips" "$bin/palladiond" build/release/cpp/ir/pld-ir; do
  [[ -x $exe ]] || { echo "n4-2d: no $exe (build first)" >&2; exit 2; }
done
scratch=$(mktemp -d "${TMPDIR:-/tmp}/pld-n4-2d.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
mkdir -p "$out"
python3 cpp/render/overlay2d/tests/strips_corpus.py --out "$scratch" --steps 1,8 --widths 8,16,32,64 \
  | sed -e "s|$scratch|<scratch>|g" | tee "$out/n4-2d-strips.jsonl"
[[ ${PIPESTATUS[0]} -eq 0 ]] || { echo "n4-2d: the strip comparison failed" >&2; exit 1; }
[[ $mode == cpu ]] && exit 0

case "${PALLADION_GATE_HOST-}" in
  mac) executors=metal,kosmickrisp ;;
  l4) executors=vulkan ;;
  *) echo 'n4-2d: the GPU part runs on the mac or l4 host' >&2; exit 2 ;;
esac
[[ -x $bin/pld-overlay2d-check ]] || { echo "n4-2d: no $bin/pld-overlay2d-check (build first)" >&2; exit 2; }
packages=""
while read -r line; do
  name=${line%%#*}; set -- $name
  [[ $# -gt 0 ]] || continue
  size=640x360
  for ((i = 2; i <= $#; i++)); do [[ ${!i} == --size ]] && { j=$((i + 1)); size=${!j}; }; done
  [[ -f $scratch/$1/scene.pldn ]] && packages+="${packages:+,}$scratch/$1/scene.pldn@$size"
done < examples/SUPPORTED
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY \
  PALLADION_GPU_HANG_TESTS PALLADION_GPU_COST MTL_SHADER_VALIDATION MTL_DEBUG_LAYER MTL_DEBUG_LAYER_ERROR_MODE
export PALLADION_BATTERY_EXECUTORS="$executors" GTEST_FILTER='Overlay2dCheck.*' PLD_OVERLAY2D_PACKAGES="$packages" \
  PLD_OVERLAY2D_STEPS=1
cpp/gpu/testkit/run_battery.sh "$bin/pld-overlay2d-check" "$out" 2>&1 \
  | sed -e "s|$scratch|<scratch>|g" -e 's|/[^[:space:]"]*/|<path>/|g' | tee "$out/n4-2d.log"
