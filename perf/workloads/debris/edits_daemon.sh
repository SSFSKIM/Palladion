# an author's pictures from a real daemon on a card, with a memo a request (own) and with one kept (kept)
P=$PWD/build/n3pack/edits; O=$PWD/build/n3out; mkdir -p $O; B=$PWD/build/release/bin; X=$(mktemp -d)
uptime; nvidia-smi --query-gpu=name,utilization.gpu,driver_version --format=csv
ask() { local a=$(date +%s%N); $B/palladion frame $1 --preset ${PRESET:-preview} --size $3 --frame $2 --png $X/p.png --no-cache > $X/said 2>&1 || { echo "FAILED $1 $2"; tail -2 $X/said; }; echo "W $4 $(( ($(date +%s%N)-a)/1000 ))"; }
for arm in ${ARMS:-own kept own kept}; do
 export PALLADION_RUNTIME_DIR=$X/$arm; mkdir -p $PALLADION_RUNTIME_DIR; chmod 700 $PALLADION_RUNTIME_DIR
 export PLD_PROBE=$O/daemon.$arm.rows; [ $arm = own ] && export PLD_OWN_MEMO=1 || unset PLD_OWN_MEMO
 $B/palladion daemon start --wait 60 > /dev/null
 for z in ${SIZES:-1920x1080 3840x2160}; do for s in orbits:900 gearbox:240; do n=${s%:*}; f=${s#*:}
  for i in 1 2 3; do ask $P/$n.plain.0.pldn $f $z warm > /dev/null; done
  for e in value text scrub; do for k in 0 1 2 3 4 5 6 7; do
   printf "M\t$n.$e.$z\n" >> $PLD_PROBE
   if [ $e = scrub ]; then ask $P/$n.plain.0.pldn $((f+(k+1)*37)) $z $arm.$n.$e.$z; else ask $P/$n.$e.$k.pldn $f $z $arm.$n.$e.$z; fi
  done; done; done; done
 printf "M\tend\n" >> $PLD_PROBE
 $B/palladion daemon stop > /dev/null 2>&1; sleep 1
done | tee $O/daemon.walls | grep -v "^W"
uptime; nvidia-smi --query-gpu=utilization.gpu --format=csv; date -u
python3 perf/workloads/debris/plan_cost.py --daemon $O/daemon.walls $O/daemon.own.rows $O/daemon.kept.rows
