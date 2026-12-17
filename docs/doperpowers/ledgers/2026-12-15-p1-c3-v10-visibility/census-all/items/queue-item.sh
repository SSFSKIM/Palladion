#!/bin/bash
# One palladion-cpu queue item (M1, C3, 2026-12-17): under flock ~/c1/c3-queue.lock for the whole item, started only
# with no live host hold (tools/lib/host_hold.py's file; unreadable refuses) and a one-minute load under 48, checked
# in the same command. Usage: queue-item.sh NAME COMMAND...  (logs to queue-items.log)
cd $HOME/c1/c3-v10-m1 || exit 1
NAME=$1; shift
exec flock $HOME/c1/c3-queue.lock bash -c '
  H=$HOME/.local/share/palladion-gate/host-hold.json
  while :; do
    if [ -e "$H" ] && python3 -c "import json,os,sys,time; p=sys.argv[1]; h=json.load(open(p)); sys.exit(0 if min(float(h[\"until\"]), os.stat(p).st_mtime+21600) > time.time() else 1)" "$H" 2>/dev/null; then
      echo "$(date -u +%FT%TZ) $0: held, waiting" >> queue-items.log; sleep 60; continue; fi
    if [ -e "$H" ] && ! python3 -c "import json,sys; json.load(open(sys.argv[1]))" "$H" 2>/dev/null; then
      echo "$(date -u +%FT%TZ) $0: hold file unreadable, waiting" >> queue-items.log; sleep 60; continue; fi
    l=$(cut -d" " -f1 /proc/loadavg); awk -v l=$l "BEGIN{exit !(l<48)}" && break; sleep 30
  done
  echo "$(date -u +%FT%TZ) $0: start at load $l" >> queue-items.log
  "$@"; rc=$?
  echo "$(date -u +%FT%TZ) $0: end exit $rc load $(cut -d" " -f1 /proc/loadavg)" >> queue-items.log
' "$NAME" "$@"
