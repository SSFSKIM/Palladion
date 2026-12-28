# sums told whole with the mirrored way always followed (c12/mirror-always), to build/told. FR="NAME:FRAME…" SEEDS="1 2" AT="8 16 32 64" REFS="9 10" REF=4096
export ENG=none; mkdir -p $TREE/build/packages/classroom; . $H53/env2.sh
export PALLADION_DAEMON_IDLE_EXIT=60 PALLADION_CACHE_DIR=$PWD/cache PALLADION_DAEMON=$PWD/palladiond; mkdir -p $PALLADION_CACHE_DIR; R=$(mktemp -d /dev/shm/c12told.XXXX); T=$TREE/build/told; mkdir -p $T
draw() {  # SEED SAMPLES AT TAG
 export PALLADION_TELL=$T PALLADION_TELL_SEED=$1 PALLADION_TELL_AT="$3" PALLADION_RUNTIME_DIR=$R/$4; mkdir -p $PALLADION_RUNTIME_DIR; chmod 700 $PALLADION_RUNTIME_DIR
 for q in $FR; do s=${q%:*} f=${q#*:}; n=$s-$f-$4; echo $n > $T/name; x=$(date +%s%N)
  timeout --foreground 900 ./palladion frame p/$s/scene.pldn --preset master-1080p --size 960x540 --light all --shutter-angle 180 --light-samples $2 --frame $f --png $T/$n.png --no-cache > $T/$n.txt 2>&1; e=$?; sleep 1
  echo "$n: exit $e $(( ($(date +%s%N) - x) / 1000000 )) ms $(grep -o '"light_grain.*' $T/$n.txt) $([ $e = 0 ] || tail -c 500 $T/$n.txt | tr '\n' ' ') $(card)"; done; ./palladion daemon stop > /dev/null 2>&1; }
a="${AT:-8 16 32 64}"; for s in ${SEEDS:-1 2}; do draw $s ${a##* } "$a" s$s; done
[ "$REFS" = none ] || for s in ${REFS:-9 10}; do draw $s ${REF:-4096} ${REF:-4096} r$s; done
rm -rf $R; ls -la $T | grep told | head -80; du -sh $T
