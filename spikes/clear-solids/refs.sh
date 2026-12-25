export BOUNCES=1024  # light goes round in a rim and a thick floor by total reflection for hundreds of faces
# refs.sh FRAMES BASE MORE VIEW SCENE...: exact pictures and views, a job for each scene
f=$1 b=$2 m=$3 v=$4; shift 4
for n in "$@"; do s=stage/$n; [ $n = clock ] && s=~/film-light/stage/clock; g=$f; [ $n = clock ] && g=8-15
  for k in 1 2 3; do $CARD $CS $s 960x540 out/$n exact:exact,$g,$b,$m view:view,$g,$v; r=$?; [ $r = 75 ] || [ $r = 124 ] || break; done; done
