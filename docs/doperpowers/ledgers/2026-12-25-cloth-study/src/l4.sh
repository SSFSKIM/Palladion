#!/bin/bash
# l4.sh NAME MINUTES args: one job of the study in the L4's line. ALONE=" " in front for kernels that have changed since they last ran on a card: they run by themselves first
cd ~/p3/src2; . ~/p3/env.sh; exec ~/bin/l4-run --name "P3-simulation: $1" --limit $2 ${ALONE:---cores 4 --gb 3 --gpu} -- python "${@:3}"
