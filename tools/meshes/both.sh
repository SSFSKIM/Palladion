#!/bin/bash
# both.sh ours|cycles <names like strawberry-meshy>...: st/<name>.glb as it was delivered, in one engine, eight views each, by Cycles the close and the whole one. What is drawn already is left; the close
# view alone is drawn anew when aim.py has looked again. Under l4-run.
w=$1; shift; cd ~/mc
for n in "$@"; do
  s=${n%-*}; o=fr/$n-$w; [ -f st/$n.glb ] || continue; unset ONLY; [ $w = cycles ] && export ONLY=0,1
  if [ -f $o/round.jpg ]; then [ $o/near.jpg -nt st/$n.aim.json ] && continue; export ONLY=0; fi
  mkdir -p $o
  if [ $w = ours ]; then SUBJECT=$s MESH=st/$n.glb LINES_=4 ./draw.sh $o --render; else SUBJECT=$s MESH=st/$n.glb LINES_=3 ./blender.sh $o; fi
  (. ~/pbw/venv/bin/activate; python3 sheet.py $o)
done
