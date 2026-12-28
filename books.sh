# books.sh: what a daemon holds, by kind: a still, a rest, a film; each arm by a daemon of its own
set -u
O=build/books; rm -rf $O; mkdir -p $O; [ "$(uname)" = Linux ] && export PLD_MEMORY_BUDGET=${PLD_MEMORY_BUDGET:-12713115648}
one() { n=$1 s=$2; shift 2; D=$O/$n; mkdir -p $D
  env BOOK_REST=${REST:-3} BOOK_FILM=${F:-120} PLD_MEMLOG=$PWD/$D/mem PLD_LOOPLOG=$PWD/$D/loop "$@" python3 tests/landing/first.py --out $D $s > $D/out 2>&1
  grep -E "drawn|FAILED" $D/out | cut -c1-120 | sed "s/^/$n: /" | if [ -z "$s" ]; then tail -3; else cat; fi; [ "$(uname)" = Darwin ] && { sysctl -n vm.swapusage kern.memorystatus_vm_pressure_level; uptime; }; }
if [ -n "${ALL:-}" ]; then F=12 one all "" A=1; [ "$ALL" = 1 ] || F=12 one all-queue "" PALLADION_GPU_QUEUE_MEMORY=1; fi
for s in ${SCENES-glass formula}; do
  one $s-default $s A=1; one $s-queue $s PALLADION_GPU_QUEUE_MEMORY=1
  for l in ${LIMITS-4000000000 3000000000 2000000000 1000000000}; do one $s-limit$((l/1000000)) $s PLD_FRAME_LIMIT=$l; one $s-qlimit$((l/1000000)) $s PLD_FRAME_LIMIT=$l PALLADION_GPU_QUEUE_MEMORY=1; done
  one $s-default2 $s A=1
done; true
