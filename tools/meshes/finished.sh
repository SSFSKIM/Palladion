#!/bin/bash
# finished.sh ours|cycles <names>...: made/<name> after the later steps, in one engine: close, whole, turned a little to both sides. Under l4-run.
w=$1; shift; cd ~/mc
for n in "$@"; do
  o=fr/$n-after-$w; [ -f $o/round.jpg ] && continue; [ -f made/$n/texture.png ] || continue; mkdir -p $o
  (eval "$(python3 finished.py $n)"; [ $w = cycles ] && export ONLY=0,1; if [ $w = ours ]; then LINES_=4 ./draw.sh $o --render; else LINES_=3 ./blender.sh $o; fi)
  (. ~/pbw/venv/bin/activate; python3 sheet.py $o)
done
