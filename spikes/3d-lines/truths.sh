#!/bin/bash
# truths.sh [name:instants ...]: the counted pictures of the cases, on a build machine. w exact with the rule of a pixel's width, s exact as it is,
# t as drawn today (four places, eight instants), n and n4 without lines (exact; the raster's four depths at the middle)
cd "$(dirname "$0")"; [ count -nt truth.cpp ] || g++ -std=c++20 -O3 -march=native -ffast-math -pthread truth.cpp -o count || exit 1
for x in ${@:-rest:1 slow:16 pan:96 wind:64 rush:128 glass:64 grow:128}; do n=${x%:*} i=${x#*:}; (
  ./count cases/$n.case truth/$n.w 8 $i wide lines; ./count cases/$n.case truth/$n.s 8 $i strict lines; ./count cases/$n.case truth/$n.t 4 8 strict lines; ./count cases/$n.case truth/$n.n 8 $i strict none; ./count cases/$n.case truth/$n.n4 4 1 strict none; echo "$n done ${SECONDS}s"); done
