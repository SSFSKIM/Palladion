#!/bin/bash
# engine_build.sh WIDTH CASE...: on the machine that built the engine (~/c1/c12-soft-copies): a package of each case as an author writes it today, and one without the copies
cd "$(dirname "$0")"; W=$1; shift; E=~/c1/c12-soft-copies; mkdir -p pk; export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_DAEMON_IDLE_EXIT=30; mkdir -p -m700 rt
# three films a case, whose cameras drift by 20, 23 and 26 mm a second: a daemon keeps what it has drawn, so the same film timed again is not drawn again. NAME-0: without copies.
for n in "$@"; do for d in 20 23 26; do (CASE=$PWD/cases/$n-$W.case DRIFT=.0$d nice -n 10 $E/tools/env python3 engine_today.py --build --out pk/$n-$d 2>&1 | grep -iE "error|refused" | cut -c1-600) & done; wait; CASE=$PWD/cases/$n-$W.case COPIES=0 nice -n 10 $E/tools/env python3 engine_today.py --build --out pk/$n-0 > /dev/null 2>&1; done; du -sh pk; ls pk | wc -l
