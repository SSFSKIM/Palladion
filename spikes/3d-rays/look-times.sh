#!/bin/bash
# look-times.sh SCENE FRAME [W H]: the study's own look-up, one view and two, by pass, and the ray arms. Under tools/measure.
S=$1 F=$2 W=${3:-1920} H=${4:-1080}; E=$HOME/3d-rays; O=$E/out/$S.$F.$W; R=$E/rows/$S.$F.$W.look
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; export SLANGC=slangc SHADERS=$PWD/spikes/3d-rays TILES=$O.tiles TIMED=${TIMED:-1.5}
$E/bin/pld-rays $E/moments/$S.$F $W $H - ${ARMS:-look:two-old,2,4,4,0,line look:two,2,4,4,0,exact+ look:one-old,1,4,4,0,line look:one-under,1,4,4,0,three+ look:one-rays,1,4,0,4,three+ look:one-8c,1,8,0,4,three+,10 look:one-16c,1,16,0,4,three+,10 look:one-8,1,8,0,4,three+ look:one-16,1,16,0,4,three+ blur:m8x4n8,8,m8x4 blur:m8x4n16,16,m8x4 blur:a32,32,m8x4,0,0,8 blur:a64,64,m8x4,0,0,8 blur:m8x4n32,32,m8x4} > $R 2>&1
STRUCTURES=1 $E/bin/pld-rays $E/moments/$S.$F $W $H - look:one-rays-8,1,4,0,4,three+ >> $R 2>&1
