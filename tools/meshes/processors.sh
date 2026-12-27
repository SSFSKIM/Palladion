#!/bin/bash
# processors.sh <threads> <names>...: the pictures by Cycles, delivered and finished, on a build machine's idle processors (`idle-run`); what is there is left.
t=$1; shift; cd ~/c1/meshes-compared; export MC=$PWD THREADS=$t LD_LIBRARY_PATH=$PWD/x/root/usr/lib/x86_64-linux-gnu; mkdir -p fr log; export ONLY=0,1
draw() { ~/bin/idle-run --threads $t -- ./blender-5.2.6-linux-x64/blender -b --python-exit-code 3 --python cycles.py -- $1 2>&1 | grep -vE "^Fra|^Saved|^$" | tail -3; LD_LIBRARY_PATH= venv/bin/python sheet.py $1; }
for n in "$@"; do s=${n%-*}
  o=fr/$n-cycles; [ -f st/$n.glb ] && [ ! -f $o/round.jpg ] && (export SUBJECT=$s MESH=st/$n.glb; b=$(date +%s); draw $o; echo "$n $(( $(date +%s) - b )) s")
  o=fr/$n-after-cycles; [ -f made/$n/texture.png ] && [ ! -f $o/round.jpg ] && (eval "$(venv/bin/python finished.py $n)"; draw $o)
done
