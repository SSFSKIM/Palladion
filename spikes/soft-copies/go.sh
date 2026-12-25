#!/bin/bash
# go.sh WIDTH "CASES" SHARP_FORMS BLUR_FORMS: on palladion-l4-spot, pictures and their errors
cd "$(dirname "$0")"; ./build.sh > /dev/null; P=$(cat py); C=$(for n in $2; do echo -n "$n-$1,"; done); C=${C%,}
ONLYBUILD=1 nice $P run.py pics $C $3,$4 > go.log 2>&1 || { tail -12 go.log | cut -c1-300; exit 1; }
~/bin/l4-run --name "soft-copies: pictures" --limit 2 --cores 2 --gb 3 --gpu -- $P run.py pics $C $3,$4 > go.log 2>&1 || { tail -12 go.log | cut -c1-300; exit 1; }
grep " ms " go.log | sed 's/ MHz.*W / /' | cut -c1-170
for n in $2; do $P judge.py $n-$1 sharp $3; $P judge.py $n-$1 blur $4; done
