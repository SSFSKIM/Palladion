#!/bin/bash
# together.sh DIR ROUNDS [warm]: three runs at once with every cache of compiled kernels empty, again and again; alone on the card. Says of each run whether its cloth is sound
cd ~/p3/$1 && . ~/p3/env.sh
# first: does anything read memory that nobody wrote? the source that failed, then today's; and today's bits on the card
for d in $1 src2; do echo "== $d"; (cd ~/p3/$d; timeout 40 python poison.py sleeve .0055 3 2>&1 | cut -c1-220); done
(cd ~/p3/src2; for a in 'sleeve .02 5' 'flag .04 5' 'drape .04 5'; do echo "bits $a"; timeout 25 python test.py bits $a 2>&1 | tail -2; done)
(cd ~/p3/src2; echo 'the shirt, every dispatch by itself'; P3_EACH=1 timeout 75 python look.py shirt .0055 9 1 shown=-3 budget=25 "tag='shirt-each'" 2>&1 | cut -c1-400 | tail -9)
dmesg 2>/dev/null | grep -c Xid; K=$(mktemp -d); [ "$3" = warm ] || export __GL_SHADER_DISK_CACHE=0
for r in $(seq $2); do
  [ "$3" = warm ] || export P3_CACHE=$K/$r; for j in 1 2 3; do (sleep 0.$((j * 3)); timeout 45 python look.py sleeve .0055 .2 2 "tag=\"together$j\"" > $K/$r-$j.log 2>&1) & done; wait
  for j in 1 2 3; do python - $K/$r-$j.log "round $r run $j" <<'E'
import re, sys
t = open(sys.argv[1]).read(); s = [float(x) for x in re.findall(r'speed ([\d.]+|nan)', t)]; p = [int(x) for x in re.findall(r'pairs (\d+)', t)]
print(sys.argv[2], 'SOUND' if len(s) == 6 and max(s) < 3 and min(p) > 300 else 'BROKEN', 'fastest', s, 'pairs', p, '' if len(s) == 6 else t[-300:])
E
  done; dmesg 2>/dev/null | grep -c Xid
done; rm -r $K
