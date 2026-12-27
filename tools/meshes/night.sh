#!/bin/bash
# night.sh meshes | paint | draw: the long work in the L40S's night slot, three chains side by side, each job 10 minutes at most; what is there is left, so start it anew at any time.
cd ~/mc; mkdir -p log; w=$1; echo $$ > log/night-$w.pid
S="rabbit bear strawberry statue crab cacao diver astronaut"
up() { case $1 in rabbit) echo 8;; bear) echo 5;; strawberry|cacao) echo 15;; crab) echo 25;; *) echo 0;; esac; }
job() { local n=$1 m=$2 c=$3 g=$4; shift 4; ~/bin/l4-run --name "meshes: $n" --limit $m --cores $c --gb $g $LINE -- "$@" >> log/$n.log 2>&1 < /dev/null; }
theirs() { while ~/bin/l4-run show | grep "^running" | grep -q "things"; do sleep 20; done; }  # study 17 takes 18 GB of the card: the paint waits meanwhile
case $w in
meshes)  # one job a mesh, then turned and thinned by the processor
  LINE="--gpu --ahead 6"
  for t in 1 2 3; do for x in trellis-rabbit pixal3d-bear trellis-statue pixal3d-statue trellis-crab pixal3d-crab trellis-cacao pixal3d-cacao trellis-diver pixal3d-diver trellis-astronaut pixal3d-astronaut trellis-astronaut-close; do
    k=${x%%-*}; s=${x#*-}; f=out/meshes/$s-$k-1_00001_.glb
    if [ ! -f $f ]; then job mesh-$x 10 2 14 bash roomy.sh python3 gen/meshes.py pic/$s.png --with $k $([ $k = pixal3d ] && echo --fov 40) --resolution 1536 --cells 768 --triangles 200000 --texture 4096 --card-gb 18; fi
    [ -f $f ] && [ ! -f st/$s-$k.glb ] && (LINE= ; job prep-$x 10 2 10 ./cpuenv.sh ./prep.sh $s $(up $s) $k=$f)
  done; done;;
paint)
  LINE="--gpu --ahead 6"; a="rabbit-hi3d rabbit-pixal3d bear-hi3d bear-trellis rabbit-meshy rabbit-trellis bear-meshy bear-pixal3d rabbit-moves rabbit-tripo bear-tripo"
  for s in strawberry statue crab cacao diver astronaut; do for r in hi3d pixal3d meshy trellis tripo; do a="$a $s-$r"; done; done
  for t in 1 2 3; do left=0
    while read -r one two; do
      for do in paint bare; do n=""; for x in $one $two; do
          [ $do = paint ] && f=pictures.json || f=texture.png; [ -f glb/$x.glb ] && [ ! -f made/$x/$f ] && { [ $do = paint ] || [ -f made/$x/pictures.json ]; } && n="$n $x"; done
        [ -n "$n" ] && { theirs; job $do-$one 10 2 14 bash roomy.sh python3 after.py $do $n; }
      done
      for x in $one $two; do [ -f made/$x/texture.png ] || left=1; case $x in rabbit*|bear*) [ -f made/$x/texture.png ] && [ ! -f made/$x/coat.npz ] && (LINE= ; job coat-$x 10 4 10 ./cpuenv.sh python3 after.py coat $x);; esac; done
    done < <(echo $a | xargs -n 2)
    [ $left = 0 ] && break; sleep 60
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
