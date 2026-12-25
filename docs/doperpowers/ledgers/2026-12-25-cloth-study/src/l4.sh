#!/bin/bash
# l4.sh NAME MINUTES args: one job of the study in the L4's line
cd ~/p3/src; . ~/p3/env.sh; exec ~/bin/l4-run --name "P3-simulation: $1" --limit $2 --cores 4 --gb 3 --gpu -- python "${@:3}"
