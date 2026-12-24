# l4.sh: the rows of this study on palladion-l4, one hold each, tried again when the guard finds the card busy
cd ~/c1/scratch-3d-rays-git
go() { n=$1; shift; for k in $(seq 30); do rc=0; tools/measure --quiet-gpu "$@" > ~/3d-rays/$n.log 2>&1 || rc=$?; echo "$(date -u +%H:%M:%S) $n try $k rc $rc" >> ~/3d-rays/queue.log; [ $rc = 75 ] || break; sleep 5; done; }
for f in "kirchhoff 1800" "hub_gear 1700" "forces 180" "flight 44" "classroom 90" "kirchhoff 400" "flight 18"; do set -- $f
  LIT=1 go engine.$1.$2 bash ~/3d-rays/engine-times.sh $1 $2
  go look.$1.$2 bash ~/3d-rays/look-times.sh $1 $2
done
