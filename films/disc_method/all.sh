#!/bin/bash
# all.sh <size> <scene>...: a video of each scene from the GPU machine, one after the other; logs in out/work
R=${R:-}   # R=--rehearse while a sentence is not bought
S=$1; shift; mkdir -p out/work
for n in "$@"; do C10_LIMIT=${L:-2} ../run film.py $R --scene $n --encode --size $S > out/work/$n.log 2>&1; echo "$n $?"; done
