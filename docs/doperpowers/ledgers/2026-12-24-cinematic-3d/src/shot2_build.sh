#!/bin/bash
# shot2_build.sh <variants,comma> <frame>: does every variant build? on eng5's processors, nothing drawn
cd "$(dirname "$0")"; H=${H:-palladion-eng5}; rsync -a --exclude __pycache__ shot2*.py kit.py run.py $H:cin3d/src/; rsync -a ../assets-index/s2/*.npz $H:cin3d/assets/s2/
ssh $H "cd ~/cin3d; for v in ${1//,/ }; do nice timeout 900 blender-5.2.6-linux-x64/blender -b --factory-startup --disable-autoexec -noaudio -t 8 -P src/run.py -- shot2 --v \$v --f ${2:-120} --no-render 2>&1 | grep -E 'BUILT|rror|File .*line|Stop' | grep -v 'CUEW\|HIPEW'; done"
