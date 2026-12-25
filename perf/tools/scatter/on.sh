#!/bin/bash
# on.sh PROGRAM ARGS...: short turns on the shared card, one after another, until the program says that it is done (it ends with 3 where more is to do)
cd "$(dirname "$0")"; for i in $(seq ${TURNS:-12}); do o=$(./go.sh 2 "$@" 2>&1 | grep -v 'waiting'); echo "$o" | grep -v 'its turn\|it used at most\|it ran\|setpgid'; echo "$o" | grep -q "more next time\|CARD FAILED" || break; done
