#!/bin/bash
# s5eng_soft.sh: colours of the soft strokes, by the target's C++, on palladion-eng4 (20 threads); after s5eng_data.sh and s5eng_bake.sh
cd "$(dirname "$0")"; H=palladion-eng4; rsync -a shot5_engine*.py shot5_paint.py shot5_engine*.cpp shot5_paint.cpp $H:c1/cin3d-s5-eng/src/
ssh -o ConnectTimeout=120 $H 'cd ~/c1/cin3d-s5-eng; d=$HOME/c1/cin3d-engine-50; eval "$($d/tools/env --print)"; export PYTHONDONTWRITEBYTECODE=1; nice -n 5 timeout 900 python3 src/shot5_engine_soft.py s5 bay 20 2>&1 | tail -30 | cut -c1-1500'
