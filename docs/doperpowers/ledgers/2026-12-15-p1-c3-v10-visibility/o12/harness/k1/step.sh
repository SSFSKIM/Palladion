#!/usr/bin/env bash
# step.sh NAME -- CMD...: fg.sh NAME, retried every 20 s while it declines for the load (rc 3); rc 9 (16:28Z) passes up.
K="$HOME/c1/c3-v10-k1"; N="$1"; shift
while :; do "$K/fg.sh" "$N" "$@" > "$K/run/$N.log" 2>&1; rc=$?; [ $rc -eq 3 ] && { sleep 20; continue; }; break; done
exit $rc
