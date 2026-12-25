#!/bin/bash
# together.sh DIR ROUNDS [warm]: three runs at once with every cache of compiled kernels empty, again and again; alone on the card. Says of each run whether its cloth is sound
cd ~/p3/$1 && . ~/p3/env.sh; K=$(mktemp -d); [ "$3" = warm ] || export __GL_SHADER_DISK_CACHE=0
for r in $(seq $2); do
  [ "$3" = warm ] || export P3_CACHE=$K/$r; for j in 1 2 3; do (sleep 0.$((j * 3)); timeout 45 python look.py sleeve .0055 .2 2 "tag=\"together$j\"" > $K/$r-$j.log 2>&1) & done; wait
  for j in 1 2 3; do python - $K/$r-$j.log "round $r run $j" <<'E'
import re, sys
t = open(sys.argv[1]).read(); s = [float(x) for x in re.findall(r'speed ([\d.]+|nan)', t)]; p = [int(x) for x in re.findall(r'pairs (\d+)', t)]
print(sys.argv[2], 'SOUND' if len(s) == 6 and max(s) < 3 and min(p) > 300 else 'BROKEN', 'fastest', s, 'pairs', p, '' if len(s) == 6 else t[-300:])
E
  done; dmesg 2>/dev/null | grep -c Xid
done; rm -r $K
