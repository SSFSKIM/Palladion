#!/bin/bash
# big.sh CASE...: on a build machine, 3840 x 2160: what the timed runs need of all, the exact pictures of those named in EXACT
cd "$(dirname "$0")"; export THREADS=${THREADS:-24} OPENBLAS_NUM_THREADS=8; P=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/venv-*/bin/python3 | head -1)
for n in "$@"; do nice -n 10 $P cases.py cases 3840 $n; c=cases/$n-3840.case o=truth/$n-3840; nice -n 10 ./count $c $o.n solids 4 32; nice -n 10 ./count $c $o.ns solids 4 1; nice -n 10 ./count $c $o.n4 solids 2 1
case " $EXACT " in *" $n "*) nice -n 10 ./count $c $o.w exact 3 96; nice -n 10 ./count $c $o.t today 2 8; nice -n 10 ./count $c $o.ws exact 6 1; nice -n 10 ./count $c $o.ts today 2 1;; esac; echo "$n ${SECONDS}s"; done
