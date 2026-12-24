#!/bin/bash
# errors.sh OUT: every form's error on the frames of frames.txt, solids alone, one line of JSON a frame in OUT.json, then as
# a table (table.py). An error is [rms, worst pixel, % of pixels over 4, over 16, x, y] in steps of 255 of the shown
# picture, against 256 places a pixel, each with the engine's own shading (edges.cpp).
E=${EDGES:-$HOME/3d-edges}; D=$(dirname "$0"); rm -f "$1.json"
while read -r scene frame; do build/release/bin/pld-edges "$1" cpp/render/frame/colour/agx.ocio "$E/solids/$scene.$frame"; done < "$D/frames.txt"
python3 "$D/table.py" "$1.json"
