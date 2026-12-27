#!/bin/bash
# prep.sh <subject> <up> <route>=<raw file> ...: stood, thinned, and where to look closely
s=$1 up=$2; shift 2; cd ~/mc
for r in "$@"; do k=${r%%=*}; n=$s-$k; f=${r#*=}; case $k in trellis|pixal3d) a=0:50;; *) a=0:180;; esac
  [ -f st/$n.glb ] || python3 stood.py $f pic/$s.png cut/$s.png st/$n.glb --up $up --around $a || continue
  [ -f glb/$n.glb ] || python3 thin.py st/$n.glb glb/$n.glb
  python3 aim.py st/$n.glb
done
