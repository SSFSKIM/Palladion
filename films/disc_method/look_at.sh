#!/bin/bash
# look_at.sh <scene> [options]: a still or a sheet of the scene; its log in out/work
R=${R:-}   # R=--rehearse while a sentence is not bought
n=$1; shift; mkdir -p out/work
../run film.py $R --scene $n --size 960x540 "$@" > out/work/$n.still.log 2>&1; echo "$n $?"; tail -25 out/work/$n.still.log
