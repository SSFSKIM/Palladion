#!/bin/bash
# s5eng_export.sh: the bay as arrays, by Blender on palladion-eng3 (12 processors), in a folder of its own there
cd "$(dirname "$0")"; H=palladion-eng3; ssh -o ConnectTimeout=120 $H 'mkdir -p ~/c1/cin3d-s5-eng/src ~/c1/cin3d-s5-eng/bay; cd ~/c1/cin3d-s5-eng; ln -sfn ~/cin3d/assets assets; mkdir -p sim; cp -n ~/cin3d/sim/* sim/ 2>/dev/null; true'
rsync -a --exclude __pycache__ ./ $H:c1/cin3d-s5-eng/src/
ssh $H 'cd ~/c1/cin3d-s5-eng && nice -n 10 timeout 900 ~/cin3d/blender-5.2.6-linux-x64/blender -b --factory-startup --disable-autoexec -noaudio -t 12 -P src/shot5_engine_export.py -- bay 2>&1 | grep -v "^$\|WARN" | tail -40 | cut -c1-3000; ls -la bay'
