#!/bin/bash
# motion.sh FRAMES CASE...: on a build machine, consecutive pictures of the cases with their exact ones and today's
cd "$(dirname "$0")"; export THREADS=${THREADS:-24} OPENBLAS_NUM_THREADS=8; P=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/venv-*/bin/python3 | head -1); F=$1; shift
for n in "$@"; do for k in $(seq 1 $F); do FRAME=$k nice -n 10 $P cases.py cases 1920 $n > /dev/null; c=cases/${n}f$k-1920.case o=truth/${n}f$k-1920; nice -n 10 ./count $c $o.w exact 4 64; nice -n 10 ./count $c $o.t today 2 8; nice -n 10 ./count $c $o.n solids 4 64; nice -n 10 ./count $c $o.n4 solids 2 1; done; echo "$n ${SECONDS}s"; done
