#!/bin/bash
# l4.sh DIR NAME MINUTES args: one job of the study in the L4's line, from ~/p3/DIR, beside others. Only once DIR's kernels have passed first.sh, alone
cd ~/p3/$1; . ~/p3/env.sh; exec ~/bin/l4-run --name "P3-simulation: $2" --limit $3 --cores 4 --gb 3 --gpu -- bash -c '[ -f passed ] || { echo "kernels that have not run alone yet"; exit 1; }; exec python "$@"' x "${@:4}"
