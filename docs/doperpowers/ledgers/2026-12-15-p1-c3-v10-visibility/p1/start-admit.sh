#!/bin/bash
# P1's run (V10, 2026-12-15): admit.py over the owner's unique construct files, through drive-admit.py.
# Usage: start-admit.sh OUT WIDTH [LIMIT] [PICK.json]. Waits for a one-minute load under 48 and 40 GB free, starts the
# driver detached in its own session (jobs at nice 10, LOADMAX 48 and the disk floor checked by the driver before each
# unit), records the driver's pid and every job's pid in OUT.pids, and writes OUT.done with the exit code.
cd $HOME/c1/c3-v10-p1 || exit 1
OUT=$1; WIDTH=$2; LIMIT=${3:-1000}; PICK=$4
B=$HOME/c1/c3-v10-suspension
while :; do l=$(cut -d" " -f1 /proc/loadavg); g=$(df -BG --output=avail $HOME | tail -1 | tr -dc 0-9); awk -v l=$l -v g=$g "BEGIN{exit !(l<48 && g>=40)}" && break; sleep 30; done
echo "start at load $l, ${g}G free, $(date -u), start script pid $$" > $OUT.start
LOADMAX=48 DFMIN_GB=40 BUDGET_MULT=1 REFROOT=$B/ref SCRATCHDIR=scratch-$OUT TEXBIN=$B/.TinyTeX/bin/x86_64-linux \
  $B/env/bin/python -I -B drive-admit.py $B/tree $OUT admit $WIDTH $LIMIT $PICK >> $OUT.log 2>&1 &
D=$!
echo "driver pid $D" >> $OUT.start
: > $OUT.pids
while kill -0 $D 2>/dev/null; do
  for p in $(ps -o pid= --ppid $D); do
    grep -q "^$p " $OUT.pids || echo "$p $(date -u +%TZ) $(ps -o args= -p $p | grep -o 'admit.py.*' | cut -c1-160)" >> $OUT.pids
  done
  sleep 20
done
wait $D; rc=$?
echo "exit $rc $(date -u)" > $OUT.done
