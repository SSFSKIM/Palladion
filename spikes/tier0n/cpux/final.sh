#!/usr/bin/env bash
# CPUX's closing row on the mini (untimed): the checks, then C0+ beside the executor to the kept form, twice, on
# S-60k (all frames), W-illus-flat (every 6th) and W-math (every 4th), 1080p and 4K, 1 thread and 10. From the
# checkout root under a gate hold: spikes/tier0n/cpux/final.sh <data dir> <out.jsonl> <commit>
set -euo pipefail
data="${1:?usage: final.sh <data dir> <out.jsonl> <commit>}"
out="${2:?}"
commit="${3:?}"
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
for c in "S-60k 1" "W-illus-flat 6" "W-math 4" "F-lanes 1" "G2-denorm-fuzz 2" "G2-denorm 1" "F-coverage 1" "F-axis 1"; do
  set -- $c
  "$B" check "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,0 2>&1 | tag check
done
for c in "S-60k 1" "W-illus-flat 6"; do
  set -- $c
  "$B" kept "$data/$1.pdl" --every "$2" --scales 1,2 --threads 0 2>&1 | tail -1 | tag kept
done
for round in 1 2; do
  for c in "S-60k 1" "W-illus-flat 6" "W-math 4"; do
    set -- $c
    "$B" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,10 --repeat 3 --arms c0,kept 2>&1 | tag "final-$round"
  done
done
echo "final: done" >&2
