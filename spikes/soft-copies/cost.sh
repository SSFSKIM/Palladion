#!/bin/bash
# cost.sh WIDTH "CASES" FORMS: untimed-quality times on palladion-l4-spot beside other jobs: only ratios count
cd "$(dirname "$0")"; ./build.sh > /dev/null; P=$(cat py); C=$(for n in $2; do echo -n "$n-$1,"; done); C=${C%,}
ONLYBUILD=1 nice $P run.py times $C $3 > cost.log 2>&1 || { tail -12 cost.log | cut -c1-300; exit 1; }
MS=${MS:-300} ~/bin/l4-run --name "soft-copies: costs" --limit 2 --cores 2 --gb 3 --gpu -- $P run.py times $C $3 > cost.log 2>&1 || { tail -12 cost.log | cut -c1-300; exit 1; }
grep " ms " cost.log | sed 's/ MHz.*W / /' | cut -c1-230
