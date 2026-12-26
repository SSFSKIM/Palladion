#!/bin/bash
# flags.sh MACHINE SPACING SECONDS BUDGET 'args' 'args' ..: several flags at once on a build machine's processor, a sheet of each to the mini
M=$1 S=$2 T=$3 B=$4; shift 4; rsync -a --exclude vk.so --exclude __pycache__ . $M:p3/src2/
i=0; for a in "$@"; do i=$((i+1)); (ssh $M "cd ~/p3/src2; LP_NUM_THREADS=5 bash lvp.sh $((B+150)) look.py flag $S $T 10 clip=True $a \"tag='f$i'\" budget=$B > ../run/f$i.log 2>&1; echo \"== $i: $a\"; cut -c1-230 ../run/f$i.log | tail -n 2; . ~/p3/env.sh; python flutter.py ../out/f$i.npz"; rsync -a "$M:p3/out/f$i.jpg" ~/.local/share/p3-simulation/) & done; wait
