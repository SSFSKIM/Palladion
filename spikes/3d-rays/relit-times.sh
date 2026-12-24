#!/bin/bash
# relit-times.sh SCENE FRAME: one view looked up, and the same with every thing that turns lit at each instant. Under tools/measure.
S=$1 F=$2 W=${3:-1920} H=${4:-1080}; E=$HOME/3d-rays; O=$E/out/$S.$F.$W; R=${ROWS:-$E/rows2}/$S.$F.$W.relit
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; export SLANGC=slangc SHADERS=$PWD/spikes/3d-rays TILES=${TILES:-$O.tiles} TIMED=${TIMED:-1.5}
$E/bin/pld-rays $E/moments/$S.$F $W $H - look:two-old,2,4,0,0,line look:one-old,1,4,0,0,line look:one,1,4,0,0,three+ > $R 2>&1
RELIGHT=0.0 $E/bin/pld-rays $E/moments/$S.$F $W $H - look:one-lit,1,4,0,0,three+ >> $R 2>&1
