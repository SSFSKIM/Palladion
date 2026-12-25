# refs.sh FRAMES BASE MORE VIEW SCENE...: exact pictures and views, a job for each scene
f=$1 b=$2 m=$3 v=$4; shift 4
for n in "$@"; do s=stage/$n; [ $n = clock ] && s=~/film-light/stage/clock
  for k in 1 2 3; do $CARD $CS $s 960x540 out/$n exact:exact,$f,$b,$m view:view,$f,$v; r=$?; [ $r = 75 ] || [ $r = 124 ] || break; done; done
