#!/bin/bash
# line.sh <job name> <minutes up to 10> <GB> <command...>: drawings on the card whenever they delay nobody, detached; the log in log/<job>.log
n=$1 m=$2 g=$3; shift 3; cd ~/mc
setsid nohup ~/bin/l4-run --background --name "meshes: $n" --limit $m --cores 2 --gb $g --gpu -- "$@" > log/$n.log 2>&1 < /dev/null &
