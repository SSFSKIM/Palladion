#!/bin/bash
# all.sh <size> <scene>...: a video of each scene from the GPU machine, one after the other
S=$1; shift
for n in "$@"; do C10_LIMIT=${L:-2} ../run film.py --rehearse --scene $n --encode --size $S > /tmp/dm/$n.log 2>&1; echo "$n $?"; done
