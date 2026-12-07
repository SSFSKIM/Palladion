#!/bin/bash
# mini has no measurement lock: wait until no other spike process renders or encodes, then run "$@".
for i in $(seq 1 1800); do
  n=$(pgrep -f "build/s3(enc)? (render|fixtures|draws|s1|run)|s3_enc|enc_bench|s3caps" | grep -v "^$$\$" | wc -l | tr -d " ")
  [ "$n" = 0 ] && break
  sleep 2
done
exec "$@"
