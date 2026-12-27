#!/bin/bash
# night.sh meshes | paint | paint2 | draw: the long work in the L40S's night slot, three chains side by side, each job 10 minutes at most; what is there is left, so start it anew at any time.
cd ~/mc; mkdir -p log; w=$1; echo $$ > log/night-$w.pid
S="rabbit bear strawberry statue crab cacao diver astronaut"
up() { case $1 in rabbit) echo 8;; bear) echo 5;; strawberry|cacao) echo 15;; crab) echo 25;; *) echo 0;; esac; }
job() { local n=$1 m=$2 c=$3 g=$4; shift 4; ~/bin/l4-run --name "meshes: $n" --limit $m --cores $c --gb $g $LINE -- "$@" >> log/$n.log 2>&1 < /dev/null; }
theirs() { while ~/bin/l4-run show | grep "^running" | grep -q "things"; do sleep 20; done; }  # study 17 takes 18 GB of the card: the paint waits meanwhile
case $w in
meshes)  # one job a mesh, then turned and thinned by the processor
  LINE="--gpu --ahead 6"
  for t in 1 2; do for x in trellis-rabbit pixal3d-bear trellis-statue pixal3d-statue trellis-crab pixal3d-crab trellis-cacao pixal3d-cacao trellis-diver pixal3d-diver trellis-astronaut pixal3d-astronaut; do
    k=${x%%-*}; s=${x#*-}; f=out/meshes/$s-$k-1_00001_.glb
    if [ ! -f $f ]; then job mesh-$x $([ $t = 0 ] && echo 10 || echo 16) 3 14 bash roomy.sh python3 gen/meshes.py pic/$s.png --with $k $([ $k = pixal3d ] && echo --fov 40) --resolution 1536 --cells 768 --triangles 200000 --texture 4096 --card-gb 18; fi
    [ -f $f ] && [ ! -f st/$s-$k.glb ] && (LINE= ; job prep-$x 2 2 10 ./cpuenv.sh ./prep.sh $s $(up $s) $k=$f) &
  done; wait; done;;
paint|paint2)  # always the first two that aren't done yet; paint2 is a second chain beside it, once there is no mesh to make
  LINE="--gpu --ahead 6"; a="rabbit-hi3d rabbit-pixal3d bear-hi3d bear-trellis rabbit-meshy rabbit-trellis bear-meshy bear-pixal3d rabbit-moves rabbit-tripo bear-tripo"
  for r in "meshy trellis" "hi3d pixal3d" tripo; do for s in strawberry statue crab cacao diver astronaut; do for x in $r; do a="$a $s-$x"; done; done; done
  mine() { mkdir made/.at-$1 2>/dev/null && echo $$ > made/.at-$1/pid && return; local p=$(cat made/.at-$1/pid 2>/dev/null); [ "$p" = $$ ] || { ! kill -0 "$p" 2>/dev/null && echo $$ > made/.at-$1/pid; }; }
  mkdir -p made; : > log/tries-$w
  while :; do n=""; do=""
    for x in $a; do
      [ -f glb/$x.glb ] && [ ! -f made/$x/texture.png ] || continue
      [ $(grep -c "^$x$" log/tries-$w) -lt 7 ] || continue
      [ -f made/$x/painted ] && k=bare || k=paint
      [ -z "$do" ] || [ $do = $k ] || continue
      mine $x || continue
      do=$k; n="$n $x"; [ $(echo $n | wc -w) = 2 ] && break
    done
    [ -z "$n" ] && { [ -f log/night.done ] && break; sleep 60; continue; }
    theirs; for x in $n; do echo $x >> log/tries-$w; done
    set -- $n; job $do-$1 10 2 17 bash roomy.sh python3 after.py $do $n
    for x in $n; do rm -rf made/.at-$x
      case $x in rabbit*|bear*) [ -f made/$x/texture.png ] && [ ! -f made/$x/coat.npz ] && (LINE= ; job coat-$x 2 4 10 ./cpuenv.sh python3 after.py coat $x) & ;; esac; done
  done;;
draw)
  LINE="--gpu --background"
  while :; do left=0
    for e in ours cycles; do [ $e = ours ] && c="1 6" || c="4 4"
      for s in $S; do n=""; m=""
        for r in hi3d pixal3d meshy trellis tripo; do x=$s-$r
          [ -f st/$x.glb ] && [ -f st/$x.aim.json ] && { [ ! -f fr/$x-$e/round.jpg ] || [ st/$x.aim.json -nt fr/$x-$e/near.jpg ]; } && n="$n $x"
          [ -f made/$x/texture.png ] && [ ! -f fr/$x-after-$e/round.jpg ] && { [ $s != rabbit ] && [ $s != bear ] || [ -f made/$x/coat.npz ]; } && m="$m $x"; done
        [ -n "$m" ] && { left=1; job after-$e-$s 6 $c ./finished.sh $e $m; }
        [ -n "$n" ] && { left=1; job draw-$e-$s 6 $c ./both.sh $e $n; }
      done; done
    [ $left = 0 ] && { [ -f log/night.done ] && break; sleep 120; }
  done;;
esac
echo "$w through" >> log/night.log
