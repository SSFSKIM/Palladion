#!/bin/bash
# motion.sh OUT: change between neighbouring frames beyond the truth's own, of 25 consecutive frames of six shots, and of 24
# frames of six stills that slide by a tenth of a pixel a frame (0.1 across, 0.06 down). OUT.json gets both; table: motion.py.
E=${EDGES:-$HOME/3d-edges}; export FEW=1; rm -f "$1.json"
while read -r scene first; do
  build/release/bin/pld-edges "$1" cpp/render/frame/colour/agx.ocio $(seq -f "$E/motion/solids/$scene.%.0f" "$first" $((first + 24)))
  build/release/bin/pld-edges "$1" cpp/render/frame/colour/agx.ocio --pan 0.1 0.06 24 "$E/motion/solids/$scene.$first"
done <<'S'
classroom 90
container_port 90
kirchhoff 1200
saddle 1200
disc_method 400
forces 180
S
