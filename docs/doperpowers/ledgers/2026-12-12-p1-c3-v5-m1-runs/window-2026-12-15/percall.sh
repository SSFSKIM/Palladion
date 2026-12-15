#!/usr/bin/env bash
# (d)'s per-call rows (timed, host-alone window): one tools/measure around the whole matrix, lock taken once.
# D 83f29fe28 (~/c1/c3-v5-entropy), B 472b10bdc (~/c1/c3-v5-gate), BASE bebba4d43 (~/c1/c3-v5-mainref), 5 rounds.
# Starts only if the one-minute load is below 4; stops its own process group after 20 minutes.
O=$HOME/v5-percall; mkdir -p $O/rt; rm -f $O/done
L=$(cut -d' ' -f1 /proc/loadavg)
if [ "$(cut -d. -f1 /proc/loadavg)" -ge 4 ]; then echo "load $L at start, not started" > $O/err; echo 3 > $O/done; exit 3; fi
echo "start $(date -u +%H:%M:%SZ) load $L" > $O/start
( sleep 1200 & S=$!; echo $S > $O/watch.pid; wait $S && echo 124 > $O/done && kill -- -$$ ) & W=$!
cd $HOME/c1/c3-v5-entropy
PALLADION_RUNTIME_DIR=$O/rt tools/measure bash $O/matrix.sh $HOME/c1/c3-v5-entropy $HOME/c1/c3-v5-gate $HOME/c1/c3-v5-mainref 5 > $O/matrix.log 2>&1
rc=$?
kill $(cat $O/watch.pid) 2>/dev/null; kill $W 2>/dev/null
echo "end $(date -u +%H:%M:%SZ) rc $rc load $(cut -d' ' -f1 /proc/loadavg)" >> $O/start
echo $rc > $O/done
