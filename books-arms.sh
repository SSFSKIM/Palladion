# On the mini: what a daemon holds over phase1's scenes. books-arms.sh mend | levers
set -u
O=build/books-$1; mkdir -p $O
one() { n=$1 s=$2; shift 2; D=$O/$n; mkdir -p $D; a=$(date +%s)
  env BOOK_REST=${REST:-0} BOOK_FILM=${F:-12} PLD_MEMLOG=$PWD/$D/mem PLD_LOOPLOG=$PWD/$D/loop "$@" python3 tests/landing/first.py --out $D $s > $D/out 2>&1
  tail -1 $D/out | cut -c1-120 | sed "s/^/$n: $(($(date +%s)-a)) s; /"; said; }
two() { n=$1 r=$2; shift 2; D=$O/$n; mkdir -p $D; env PLD_MEMLOG=$PWD/$D/mem "$@" python3 books-still.py $D $r glass cut > $D/out 2>&1; echo "$n: $(tr '\n' ' ' < $D/out | cut -c1-300)"; said; }
said() { echo "  $(date +%s) $(sysctl -n vm.swapusage) level $(sysctl -n kern.memorystatus_vm_pressure_level) $(uptime | sed 's/.*load/load/')"; }
said
if [ $1 = mend ]; then
  one all "" A=1; one all-warn "" PLD_TRY_WARN=250
  echo "mend done"; exit 0
fi
# The second still: at the level given, whatever the system says; the rest between stills is 5 s, so each rule has acted.
two still-normal 5 PLD_TRY_LEVEL=1; two still-warn250 5 PLD_TRY_LEVEL=2 PLD_TRY_WARN=250; two still-warn3000 5 PLD_TRY_LEVEL=2 PLD_TRY_WARN=3000
two still-quick-warn3000 1 PLD_TRY_LEVEL=2 PLD_TRY_WARN=3000; two still-quick-warn250 1 PLD_TRY_LEVEL=2 PLD_TRY_WARN=250; two still-normal2 5 PLD_TRY_LEVEL=1
F=12; for r in 1 2; do one film-normal$r "glass cut" PLD_TRY_LEVEL=1; one film-warn$r "glass cut" PLD_TRY_LEVEL=2 PLD_TRY_WARN=250; done
S="default figure globe footage glass cut"
one some "$S" A=1; one some-scene "$S" PLD_TRY_SCENE=1; one some-idle "$S" PLD_TRY_IDLE_MS=2000
one some-share "$S" PLD_MEMORY_BUDGET=6000000000; one some-queue "$S" PALLADION_GPU_QUEUE_MEMORY=1
REST=3; one formula formula A=1; one formula-queue formula PALLADION_GPU_QUEUE_MEMORY=1
one glass-queue glass PALLADION_GPU_QUEUE_MEMORY=1; one glass-limit "glass" PLD_FRAME_LIMIT=3000000000
echo "levers done"
