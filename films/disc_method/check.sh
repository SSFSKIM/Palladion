#!/bin/bash
# check.sh <scene>...: lint, strict and a storyboard of each scene, a picture every three seconds
R=${R:-}   # R=--rehearse while a sentence is not bought
for n in "$@"; do ../run film.py $R --scene $n --strict --storyboard --every 3 --size 960x540 > out/work/$n.check.log 2>&1; echo "$n $?"; done
