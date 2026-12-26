#!/bin/bash
# both.sh ours|cycles <names like strawberry-meshy>...: st/<name>.glb as it was delivered, in one engine, eight views each; what is drawn already is left. Under l4-run.
w=$1; shift; cd ~/mc
for n in "$@"; do
  s=${n%-*}; [ $s = astronaut-close ] && continue; o=fr/$n-$w; [ -f $o/round.jpg ] && continue; [ -f st/$n.glb ] || continue
  mkdir -p $o
  if [ $w = ours ]; then SUBJECT=$s MESH=st/$n.glb LINES_=4 ./draw.sh $o --render; else SUBJECT=$s MESH=st/$n.glb LINES_=3 ./blender.sh $o; fi
  (. ~/pbw/venv/bin/activate; python3 sheet.py $o)
done
