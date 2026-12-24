#!/bin/bash
# look.sh <shot> <variant> <frames> [scale] [samples] [finish keys...]: draw on eng5's processors, finish there, bring the pictures to frames/<shot>/<variant>/
set -e; S=$1; V=$2; F=$3; K=""; SC=${4:-50}; SM=${5:-32}; shift 5 || shift $#; HOST=${HOST:?the machine that draws}; cd "$(dirname "$0")"; [ "$HOST" = l40s ] && { K="flock look.lock"; T="${T--t 3}"; }
rsync -a --exclude __pycache__ ./ $HOST:cin3d/src/
O=look/$S/$V; ssh $HOST "cd ~/cin3d && { [ ! -f env.sh ] || . ./env.sh; } && rm -rf exr/$O png/$O && $K nice -n 10 timeout ${LIMIT:-300} blender-5.2.6-linux-x64/blender -b --factory-startup --disable-autoexec -noaudio ${T--t 16} -P src/run.py -- $S --v $V --f $F --scale $SC --samples $SM --still $CAM --out exr/$O 2>&1 | grep -E 'BUILT|FRAME|Error|error:|line [0-9]|DONE|device|Traceback|xWARNx' ; venv/bin/python src/finish.py exr/$O png/$O $*"
mkdir -p ../frames/$S/$V; rsync -a --delete $HOST:cin3d/png/$O/ ../frames/$S/$V/
