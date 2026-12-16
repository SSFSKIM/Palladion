#!/bin/bash
# Stops P1's run OUT by its own pids only: the driver (from OUT.start), then each recorded job and its children.
cd $HOME/c1/c3-v10-p1 || exit 1
OUT=$1
D=$(grep -o 'driver pid [0-9]*' $OUT.start | grep -o '[0-9]*$')
[ -n "$D" ] && kill $D 2>/dev/null
for p in $(cut -d" " -f1 $OUT.pids); do
  for c in $(ps -o pid= --ppid $p); do kill $c 2>/dev/null; done
  kill $p 2>/dev/null
done
echo "stopped $(date -u)" >> $OUT.start
