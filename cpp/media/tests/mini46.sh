#!/bin/bash
# palladion master on the Mac, today's renderer against the frame loop with C12's 2D function, for timing only.
set -e
O="$HOME/.local/share/am46"; rm -rf "$O"; mkdir -p "$O"; trap 'rm -rf "$O"' EXIT
tools/bootstrap 2>&1 | tail -1
tools/env cmake --preset release >/dev/null
tools/env cmake --build --preset release 2>&1 | tail -1
sleep 20
tools/env python3 -u -B cpp/media/tests/master_scenes.py "$O/s" --presets master-1080p,master-4k --paths present,n5 --blocks 2 --scenes \
  linearity recap projectile illustration classroom volume cube_shell discs expr_surface foundation_seams physics thin_film || true
echo "##### json"; cat "$O"/s/scenes-*.json | python3 -c 'import json,sys; print(json.dumps(json.load(sys.stdin)))'
