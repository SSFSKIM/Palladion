#!/bin/bash
# shots.sh [names]: the close shot of each subject, on the L4; run under l4-run
cd ~/things; declare -A S
S[strawberry]="WIDE=2.6 LOOK=0,0,.5"
S[halved]="WIDE=2.2 LOOK=0,0,.52"
S[loaf]="WIDE=2.3 LOOK=0,0,.5"
S[rabbit]="WIDE=.95 LOOK=0,0,.70 TABLE=0 NOSE=.345,.905 EYE=.4805,.62 EYESIZE=.031"
S[wing]="WIDE=1.25 LOOK=0,0,.70 TABLE=0"
S[twig]="WIDE=1.5 LOOK=0,0,.6 TABLE=0"
S[lion]="WIDE=1.1 LOOK=.3,0,.72 TABLE=0"
S[poppy]="WIDE=.85 LOOK=0,0,.8 TABLE=0"
for n in "$@"; do if [ -n "$MEND" ]; then export TAG; T=tools/tmp-$n-$TAG.npz; [ -n "$DRAW" ] || env N=$n ${S[$n]} $MORE env PYTHONPATH=$HOME/things/site ~/pbw/venv/bin/python tools/coat.py $T || exit 1; [ -z "$PREP" ] || continue; env N=$n ${S[$n]} $MORE TABLE_OF=$HOME/things/$T tools/draw.sh tools/mend.py out/${TAG}$n.jpg; rm -f $T; continue; fi; [ -f tools/glb/${GLB:-$n}.glb ] && env THING=glb/${GLB:-$n}.glb ${S[$n]} $MORE tools/draw.sh tools/near.py out/${TAG}$n.jpg; done
