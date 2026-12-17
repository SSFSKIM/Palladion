#!/bin/bash
# Stops the census run OUT for a host-alone slot, by recorded pids only, each checked against its command line first (a
# recorded pid that ended may have been reused): the start script (so it writes no done marker), then the driver's
# current jobs (its children, listed before the driver stops), then the driver. Records the stop in OUT.start.
cd $HOME/c1/c3-v10-m1 || exit 1
OUT=$1
S=$(grep -o 'start script pid [0-9]*' $OUT.start | tail -1 | grep -o '[0-9]*$')
D=$(grep -o 'driver pid [0-9]*' $OUT.start | tail -1 | grep -o '[0-9]*$')
J=$(ps -o pid= --ppid $D 2>/dev/null)
ps -o args= -p $S 2>/dev/null | grep -q start-census.sh && kill $S
for p in $J; do ps -o args= -p $p | grep -q admit-census.py && kill $p; done
ps -o args= -p $D 2>/dev/null | grep -q drive-census.py && kill $D
sleep 3
n=$(grep -c '"t": "unit"' $OUT)
echo "paused $(date -u): units done $n; stopped start script $S, driver $D, jobs $(echo $J)" >> $OUT.start
echo "units done $n"
for p in $S $D $J; do ps -p $p -o pid=,args= && echo "STILL ALIVE $p"; done
echo "checked pids: $S $D $J"
