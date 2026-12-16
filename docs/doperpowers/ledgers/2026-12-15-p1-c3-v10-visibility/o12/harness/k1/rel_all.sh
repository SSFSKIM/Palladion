#!/usr/bin/env bash
# rel_all.sh: the hand and shrink cases' release records, one set at a time (each waits for load < 48).
K="$HOME/c1/c3-v10-k1"
for s in hand shrink/hD shrink/hG shrink/hO shrink/v55r3 shrink/v55r2 shrink/v55r1; do
  n=${s//\//-}
  while :; do "$K/release.sh" "$n" "$K/$s"; rc=$?; [ $rc -eq 3 ] && { sleep 20; continue; }; break; done
  [ $rc -eq 9 ] && exit 9
done
