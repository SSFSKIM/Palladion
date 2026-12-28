#!/bin/bash
# first.sh DIR: what changed kernels run first on a card, alone: memory that nobody wrote, today's bits, and every dispatch of a figure's shirt by itself
cd ~/p3/$1 && . ~/p3/env.sh
timeout 30 python poison.py sleeve .0055 3 2>&1 | cut -c1-160
for a in 'crushed .02 5' 'flag .04 5' 'drape .04 12'; do echo "bits $a"; timeout 25 python test.py bits $a 2>&1 | tail -2; done
echo 'the shirt, every dispatch by itself'; P3_EACH=1 timeout 60 python look.py shirt .0055 9 1 shown=-3 budget=9 "tag='shirt-each'" 2>&1 | cut -c1-400 | tail -4
echo 'the flag, every dispatch by itself'; P3_EACH=1 timeout 30 python look.py flag .0125 1 1 budget=5 "tag='flag-each'" 2>&1 | cut -c1-400 | tail -3
dmesg 2>/dev/null | grep -c Xid; touch ~/p3/$1/passed
