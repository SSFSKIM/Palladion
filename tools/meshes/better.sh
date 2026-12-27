#!/bin/bash
# better.sh: what was painted before the eyes and the relief were mended, made anew from there: two animals a job, then the plain things. Started again, it goes on.
cd ~/mc; echo $$ > log/better.pid
run() { ~/bin/l4-run --name "meshes: eyes and coat, $2" --limit 10 --cores 3 --gb 14 --gpu --ahead 3 -- bash roomy.sh bash -c "$1" >> log/better-$2.log 2>&1 < /dev/null; }
for t in 1 2 3 4; do
  while read -r a b; do n=""; for x in $a $b; do [ -f made/$x/calm ] || n="$n $x"; done
    [ -n "$n" ] && run "python3 after.py eyes $n; python3 after.py calm \$(for x in $n; do [ -f made/\$x/sighted ] && echo \$x; done)" $a
  done < <(echo rabbit-meshy bear-meshy rabbit-pixal3d bear-trellis rabbit-hi3d bear-hi3d rabbit-moves bear-tripo rabbit-tripo bear-pixal3d | xargs -n 2)
  n=""; for x in statue-meshy statue-trellis strawberry-meshy strawberry-trellis crab-meshy crab-trellis; do [ -f made/$x/texture.png ] && [ ! -f made/$x/calm ] && [ log/better.start -nt made/$x/texture.png ] && n="$n $x"; done
  [ -n "$n" ] && run "python3 after.py calm $n" things
done; echo through >> log/better.done
