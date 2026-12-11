#!/usr/bin/env bash
# CPUX's A/B of one runtime switch (untimed): the checks first (check against G2's model with the switch at each value),
# then C0+ beside the executor to the kept form, the two values alternated twice, S-60k (all frames) and W-illus-flat
# (every 6th), 1080p and 4K, 1 thread and all. From the checkout root, on the mini under a gate hold:
#   spikes/tier0n/cpux/ab.sh <data dir> <out.jsonl> <commit> <VAR> <reference value> <candidate value>
set -euo pipefail
data="${1:?usage: ab.sh <data dir> <out.jsonl> <commit> <VAR> <ref> <cand>}"
out="${2:?}"
commit="${3:?}"
var="${4:?}"
va="${5?}"
vb="${6?}"
B=build/release/bin/tier0n-cpux
tag() {
  python3 -c '
import json, os, sys
commit, sec = sys.argv[1:3]
for l in sys.stdin:
    if not l.startswith("{"):
        sys.stderr.write(l); continue
    j = json.loads(l)
    j.update(host="mini", commit=commit, section=sec, untimed=True, load_1m=os.getloadavg()[0])
    print(json.dumps(j), flush=True)
' "$commit" "$1" | tee -a "$out"
}
bad=0
for v in "$va" "$vb"; do
  for c in "S-60k 1" "W-illus-flat 6" "F-lanes 1" "G2-denorm-fuzz 2" "F-coverage 1"; do
    set -- $c
    env "$var=$v" "$B" check "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,0 2>&1 | tag "check-$var=$v" || bad=1
  done
done
[[ $bad == 0 ]] || { echo "ab: a check differs; no A/B" >&2; exit 1; }
for round in 1 2; do
  for v in "$va" "$vb"; do
    for c in "S-60k 1" "W-illus-flat 6"; do
      set -- $c
      env "$var=$v" "$B" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,0 --repeat 3 --arms c0,kept 2>&1 |
        tag "ab-$var=$v"
    done
  done
done
echo "ab: done" >&2
