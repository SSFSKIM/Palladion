#!/bin/bash
# timed.sh SHARP_FORMS BLUR_FORMS WIDTH CASE...: on palladion-l4, rows for the record, under the measuring lock; everything is made ready before the lock is taken. The first round of a process is not read.
cd "$(dirname "$0")"; ./build.sh > /dev/null; P=$(cat py); F=$1,$2; W=$3; shift 3; C=$(for n in "$@"; do echo -n "$n-$W,"; done); C=${C%,}
ONLYBUILD=1 nice $P run.py times $C $F || exit 1
flock -w 20000 ~/locks/measure env MS=${MS:-400} timeout 590 $P run.py times $C $F 2>&1 | grep -v upload
