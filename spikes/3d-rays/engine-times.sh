#!/bin/bash
# engine-times.sh SCENE FRAME [W H]: the engine's passes with two views and with one, solids alone and unlit, then the
# whole scene as it is; 40 frames about the study's, three runs of each. Under tools/measure.
S=$1 F=$2 W=${3:-1920} H=${4:-1080}; E=$HOME/3d-rays; R=$E/rows/$S.$F.$W; mkdir -p $E/rows
cd ~/c1/scratch-3d-rays-git; eval "$(tools/env --print)"; from=$((F > 20 ? F - 20 : 0)); [ $S = flight ] && [ $F -gt 78 ] && from=78
run() { local name=$1; shift; (sleep 1.2; nvidia-smi --query-gpu=clocks.sm,power.draw,temperature.gpu --format=csv,noheader,nounits) > $R.$name.smi & for k in 1 2 3; do env "$@" build/release/bin/pld-frame-stages passes $E/pkg/$S/scene.pldn $from 40 $W $H 8v 2>&1; done > $R.$name; wait; }
run two PLD_SOLIDS=1
run one PLD_SOLIDS=1 PLD_ONE_VIEW=1
[ -n "$LIT" ] && run lit NODES=1
true
