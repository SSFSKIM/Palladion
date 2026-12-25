#!/bin/bash
# film_sheet.sh NAME FRAMES: chosen frames of an engine film on the L4 as one picture, 3 across, brought to the mini with the film
D=~/.local/share/p3-simulation/engine; mkdir -p $D; Q=$(echo "$2" | sed 's/ /)+eq(n\\,/g; s/^/eq(n\\,/; s/$/)/')
ssh palladion-l4-spot ". ~/p3/env.sh; cd ~/p3/engine/$1; nice \$FFMPEG -loglevel error -y -i $1.mp4 -vf 'select=$Q,scale=960:-1,tile=3x3' -frames:v 1 -update 1 -q:v 2 s.jpg"; scp -q palladion-l4-spot:p3/engine/$1/s.jpg $D/$1.jpg; scp -q palladion-l4-spot:p3/engine/$1/$1.mp4 $D/
