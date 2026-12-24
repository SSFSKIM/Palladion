#!/bin/bash
# look-times.sh SCENE FRAME [W H]: the study's own look-up, one view and two, by pass, and the ray arms. Under tools/measure.
S=$1 F=$2 W=${3:-1920} H=${4:-1080}; E=$HOME/3d-rays; O=$E/out/$S.$F.$W; R=${ROWS:-$E/rows}/$S.$F.$W.look
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; export SLANGC=slangc SHADERS=$PWD/spikes/3d-rays TILES=${TILES:-$O.tiles} TIMED=${TIMED:-1.5}
$E/bin/pld-rays $E/moments/$S.$F $W $H - ${ARMS:-look:two-old,2,4,4,0,line look:two,2,4,4,0,exact+ look:one-old,1,4,0,0,line look:one,1,4,0,0,three+ look:one-rays,1,4,0,4,three+ look:one-8,1,8,0,0,three+ look:one-16,1,16,0,0,three+} > $R 2>&1
