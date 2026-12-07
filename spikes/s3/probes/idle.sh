#!/bin/bash
# For mini, under its lock: ~/locks/measure probes/idle.sh <command>. Also waits until no spike binary runs outside the
# lock. Matches process names only (pgrep -x), never command lines, so scripts waiting on the lock do not count.
for i in $(seq 1 900); do
  n=$(pgrep -x 's3|s3caps|s3enc|s3_smoke|enc_bench' | wc -l | tr -d " ")
  [ "$n" = 0 ] && break
  sleep 2
done
exec "$@"
