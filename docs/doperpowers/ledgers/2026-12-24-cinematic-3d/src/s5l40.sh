#!/bin/bash
# s5l40.sh <version> <frames,...>: stills of out/<version> (s5eng_build.sh) drawn on the L40S, one at a time, to frames/shot5_engine/<version>/NNNN.jpg
cd "$(dirname "$0")"; O=$1; F=$2; ssh -o ConnectTimeout=120 l40s "mkdir -p ~/cin3d/s5eng/{bin,pk,blobs,out/$O}"; rsync -a shot5_engine_draw.sh l40s:cin3d/s5eng/
ssh l40s "cd ~/cin3d/s5eng; ~/bin/from-eng eng4 cin3d-engine-50/build/release/bin/ bin/ > /dev/null; ~/bin/from-eng eng4 cin3d-s5-eng/out/$O/ pk/$O/ | tail -1; timeout ${LIMIT:-300} bash shot5_engine_draw.sh $O ${F//,/ } 2>&1; cat out/$O/last.json | head -c ${CUT:-1500}"
mkdir -p ../frames/shot5_engine/$O ${TMPDIR:-/tmp}/s5e/png/$O; for f in ${F//,/ }; do g=$(printf %04d $f); rsync -a l40s:cin3d/s5eng/out/$O/$g.png ${TMPDIR:-/tmp}/s5e/png/$O/ && sips -s format jpeg -s formatOptions 88 ${TMPDIR:-/tmp}/s5e/png/$O/$g.png --out ../frames/shot5_engine/$O/$g.jpg > /dev/null; done
