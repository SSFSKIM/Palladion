#!/bin/bash
# seen.sh <names>...: a finished thing in our engine, one short job each, in the order given, as soon as it is there
cd ~/mc; for t in $(seq 400); do left=0
  for x in "$@"; do [ -f fr/$x-after-ours/round.jpg ] && continue; left=1
    case $x in rabbit*|bear*) [ -f made/$x/calm ] || continue;; *) [ -f made/$x/texture.png ] || continue; [ log/better.start -nt made/$x/texture.png ] && [ ! -f made/$x/calm ] && continue;; esac
    ~/bin/l4-run --name "meshes: a look at $x" --limit 2 --cores 1 --gb 3 --gpu -- ./finished.sh ours $x >> log/seen-$x.log 2>&1 < /dev/null; done
  [ $left = 0 ] && break; sleep 90; done; echo through >> log/seen.done
