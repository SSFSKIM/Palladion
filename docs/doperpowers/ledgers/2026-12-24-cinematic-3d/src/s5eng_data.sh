#!/bin/bash
# s5eng_data.sh: bakes light and packs meshes and marks on palladion-eng4 (20 threads); needs bay/ there (s5eng_export.sh, copied over)
cd "$(dirname "$0")"; H=palladion-eng4; rsync -a shot5_engine*.py shot5_paint.py shot5_engine_bake.cpp $H:c1/cin3d-s5-eng/src/
ssh -o ConnectTimeout=120 $H 'cd ~/c1/cin3d-s5-eng; d=$HOME/c1/cin3d-engine-50; eval "$($d/tools/env --print)"; export PYTHONDONTWRITEBYTECODE=1; nice -n 5 timeout 900 python3 src/shot5_engine_data.py bay bay/shot5-marks-fdf4a18bb1e7.npz s5 20 2>&1 | tail -30 | cut -c1-1500'
