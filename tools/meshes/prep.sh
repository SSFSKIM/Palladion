#!/bin/bash
# prep.sh <subject> <up> <route>=<raw file> ...: stood and thinned
s=$1 up=$2; shift 2; cd ~/mc
for r in "$@"; do n=$s-${r%%=*}; f=${r#*=}
  [ -f st/$n.glb ] || python3 stood.py $f pic/$s.png cut/$s.png st/$n.glb --up $up || continue
  [ -f glb/$n.glb ] || python3 thin.py st/$n.glb glb/$n.glb
done
