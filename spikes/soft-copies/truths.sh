#!/bin/bash
# truths.sh WIDTH CASE...: the counted pictures, on a build machine. w exact, t as drawn today (four places, eight moments), n without copies, n4 the raster's four depths in the middle; with s: the shutter closed
cd "$(dirname "$0")"; mkdir -p truth; [ truth -ef truth ] && [ count -nt truth.cpp ] || g++ -std=c++20 -O3 -march=native -ffast-math -pthread truth.cpp -o count || exit 1; W=$1; shift
for n in "$@"; do c=cases/$n-$W.case o=truth/$n-$W; ./count $c $o.w exact 4 ${T:-128}; ./count $c $o.t today 2 8; ./count $c $o.n solids 4 64; ./count $c $o.ws exact 8 1; ./count $c $o.ts today 2 1; ./count $c $o.ns solids 8 1; ./count $c $o.n4 solids 2 1; echo "$n done ${SECONDS}s"; done
