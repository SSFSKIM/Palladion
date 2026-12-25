#!/bin/bash
# s5eng_clips.sh "<version>:<switches>" ...: builds each on palladion-eng4, draws all its frames on the L40S (detached there), brings the mp4 to clips/shot5-engine-<version>.mp4
cd "$(dirname "$0")"; rsync -a shot5_engine_clip.sh shot5_engine_draw.sh l40s:cin3d/s5eng/
for a in "$@"; do O=${a%%:*}; [ -n "$NOBUILD" ] || TAILN=5 ./s5eng_build.sh $O "${a#*:}" | grep "real\|rror"; ssh -o ConnectTimeout=120 l40s "cd ~/cin3d/s5eng; ~/bin/from-eng eng4 cin3d-s5-eng/out/$O/ pk/$O/ > /dev/null; rm -f clip-$O.log; (FRESH=1 setsid nohup bash shot5_engine_clip.sh $O > clip-$O.log 2>&1 &)"
 for i in $(seq 60); do sleep 6; ssh -o ConnectTimeout=60 l40s "grep -q 'CLIP DONE' ~/cin3d/s5eng/clip-$O.log" 2>/dev/null && break; done; ssh l40s "cat ~/cin3d/s5eng/clip-$O.log"; rsync -a --partial --timeout=90 l40s:cin3d/s5eng/out/$O/clip.mp4 ../clips/shot5-engine-$O.mp4; done; ls -la ../clips | grep shot5-engine
