#!/usr/bin/env bash
# The one-step passes, then the same frames through today's renderer, on one machine back to back.
# tests/one_step.cpp says what the scenes are. Run by the n4-view3d-onestep-time job.
set -euo pipefail
bin=${1:?missing build bin directory}
out=${2:?missing artifact directory}
bash cpp/render/view3d/check.sh "$bin/pld-view3d-onestep" "$out" onestep-time
# Each platform's own transparency variant, as shipped.
variant=abuf_px_cs
if [[ ${PALLADION_GATE_HOST-} == mac ]]; then variant=tile; fi
for scene in "" --opaque; do
  for size in 1080p 4k; do
    # Three frames in flight is how it ships; one is how the passes above are submitted. A split by
    # pass costs time of its own, so its figures are shares, read against the plain runs.
    for arm in "--slots 3" "--slots 1" "--slots 1 --passes all"; do
      echo "today scene=${scene:-w3d} size=$size arm=${arm// /_}"
      # shellcheck disable=SC2086  # the arms are lists of words
      "$bin/pld-w3d" --size "$size" --steps 1 --frames 60 --hold 317 --no-overlay $scene --transparency "$variant" $arm
    done
  done
done
