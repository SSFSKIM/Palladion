#!/bin/bash
# The whole-set census's run (M1 for V10, 2026-12-16) on palladion-cpu, the only C3 non-gate work there.
# Usage: start-census.sh OUT WIDTH PICK.json REV. Waits for a one-minute load under 48 and 50 GB free, starts the driver
# detached in its own session (jobs at nice 10; LOADMAX 48 and the disk floor checked by the driver before each unit),
# with its own PALLADION_RUNTIME_DIR (mode 700); records the driver's pid in OUT.start (append: a restart adds a line),
# every job's pid in OUT.pids, the load every 20 s in OUT.loads, and OUT.done with the exit code. A rerun with the
# same OUT resumes: the driver skips every unit with a unit line. stop-census.sh OUT stops it by these pids.
cd $HOME/c1/c3-v10-m1 || exit 1
OUT=$1; WIDTH=$2; PICK=$3; REV=$4
B=$HOME/c1/c3-v10-suspension
export PALLADION_RUNTIME_DIR=$HOME/c1/c3-v10-m1/rt; mkdir -p -m 700 $PALLADION_RUNTIME_DIR; chmod 700 $PALLADION_RUNTIME_DIR
while :; do l=$(cut -d" " -f1 /proc/loadavg); g=$(df -BG --output=avail $HOME | tail -1 | tr -dc 0-9); awk -v l=$l -v g=$g "BEGIN{exit !(l<48 && g>=50)}" && break; sleep 30; done
echo "start at load $l, ${g}G free, $(date -u), origin/main $REV, mode ${MODE:-census}, width $WIDTH, start script pid $$" >> $OUT.start
LOADMAX=48 DFMIN_GB=50 BUDGET_MULT=1 REFROOT=$B/ref SCRATCHDIR=scratch-$OUT TEXBIN=$B/.TinyTeX/bin/x86_64-linux \
  $B/env/bin/python -I -B drive-census.py $B/tree $OUT ${MODE:-census} $WIDTH 1000000 $PICK >> $OUT.log 2>&1 &
D=$!
echo "driver pid $D" >> $OUT.start
touch $OUT.pids
while kill -0 $D 2>/dev/null; do
  for p in $(ps -o pid= --ppid $D); do
    grep -q "^$p " $OUT.pids || echo "$p $(date -u +%TZ) $(ps -o args= -p $p | grep -oE '(admit-census|admit-ratio|admit-fp|admit-unita|admit-morph|admit-stale|admit-stale2|admit-sa|admit-a5|admit-nc|admit-cpf|admit-cp|admit-m1bxf|admit-m1bx|admit-m1bf|admit-m1b|admit-rfps|admit-rr|plain).py.*' | cut -c1-160)" >> $OUT.pids
  done
  echo "$(date -u +%FT%TZ) $(cut -d' ' -f1-3 /proc/loadavg)" >> $OUT.loads
  sleep 20
done
wait $D; rc=$?
echo "exit $rc $(date -u)" >> $OUT.done
