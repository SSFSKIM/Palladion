#!/usr/bin/env bash
# Runs one step (redraw or cover) once, starting only below a one-minute load of 48 (read just before the start).
cd "$HOME/c1/c3-v10-redraw"
S=$1
until L=$(cut -d" " -f1 /proc/loadavg); awk -v l=$L "BEGIN{exit !(l<48)}"; do sleep 30; done
echo "start $(date -u +%FT%TZ) load $L free $(df -BG --output=avail ~ | tail -1 | tr -d ' ')" > $S.start
P=$HOME/c1/c3-v10-p1
if [ "$S" = redraw ]; then
  timeout 3600 nice -n 10 env -i HOME=$HOME PATH=/usr/bin:/bin $HOME/c1/c3-v10-suspension/env/bin/python -I redraw.py \
    $HOME/c1/c3-v10-suspension/ref scenes.json $P/copies.json out > redraw.log 2>&1
else
  timeout 14400 nice -n 10 env -i HOME=$HOME PATH=/usr/bin:/bin python3 -I cover.py $P/admit.jsonl $P/run6-core.jsonl \
    $P/copies.json $P/classes.json out > cover.log 2>&1
fi
echo "exit $? $(date -u +%FT%TZ) load $(cut -d' ' -f1 /proc/loadavg)" > $S.done
