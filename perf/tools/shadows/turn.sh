#!/bin/bash
# turn.sh COMMAND...: takes the measurement lock when the GPU is empty, tries again while it is not
for i in $(seq 200); do (h=$PWD; c=$(printf "%q " "$@"); cd meas && tools/env tools/measure --quiet-gpu --hold-clocks bash -c "cd $h; $c") > log/turn.$$ 2>&1; rc=$?
  if ! grep -q "refused --" log/turn.$$; then cat log/turn.$$; rm log/turn.$$; exit $rc; fi
  grep -q "refused --after" log/turn.$$ && echo "someone came in; again"; sleep 15; done; exit 75
