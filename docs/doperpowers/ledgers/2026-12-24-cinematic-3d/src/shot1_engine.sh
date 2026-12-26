#!/bin/bash
# shot1_engine.sh <script> <name> <frame indices, comma> [VAR=.. ...]: build shot1_engine.py | shot2_engine.py on the L40S machine and draw frames of it there; jpgs to frames/<shot>_engine/look/
cd "$(dirname "$0")"; S=$1; N=$2; F=$3; shift 3; H=l40s; R=cin3d/s12eng
rsync -a $S.py $S.slang $H:$R/ && ssh -o ConnectTimeout=120 $H "cd ~/$R; . ./env.sh; export $*; mkdir -p out/$N; { [ -n \"$NOBUILD\" ] || timeout 280 nice -n 10 taskset -c 0-2 python3 $S.py --out pk/$N --build 2>&1 | cut -c1-900 | tail -${TAILN:-14}; ls -la pk/$N | grep pldn; }; for f in \$(echo $F | tr , ' '); do flock -w 100 my.lock nice -n 5 taskset -c 0-2 timeout 170 palladion frame pk/$N/$S.pldn --preset master-1080p --frame \$f --png out/$N/\$(printf %04d \$f).png --no-cache ${SHUT---shutter-angle 180} 2>&1 | cut -c1-700 | tail -3; done; ~/cin3d/venv/bin/python -c \"
import glob; from PIL import Image
for p in glob.glob('out/$N/*.png'): Image.open(p).convert('RGB').save(p[:-4] + '.jpg', quality=93)\""
O=../frames/${S%%_*}_engine/look/$N; mkdir -p $O; rsync -a --include='*.jpg' --exclude='*' $H:$R/out/$N/ $O/; ls -la $O
