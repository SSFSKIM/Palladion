#!/bin/bash
# card.sh <log> <name> <minutes> <command...>: one job of this study at a time on l40s, once 18 GB of its card are free. Run it there, detached.
log=$1 name=$2 minutes=$3; shift 3
exec 9> ~/pbw/things/${LOCK:-.one}; flock 9    # one of ours at a time, however many wait
~/bin/l4-run --name "things: $name" --limit $minutes --cores 2 --gb ${GB:-26} --gpu --ahead ${AHEAD:-1} -- bash $HOME/pbw/things/roomy.sh "$@" > $log 2>&1 9>&-
