#!/usr/bin/env bash
# CPUX's NEON mask kernels against each other (untimed; arm64): first the checks (lanecheck: the default kernel against
# the int64 path at both grids; check: the executor against G2's model), then an A/B of the executor to the kept form
# beside C0+, CPUX_LANES=neon1 (the first kernel) and the default (mask_neon2) alternated twice, 1 thread and all.
# From the checkout root, on the mini under a gate hold:
#   tools/gate hold mac --timeout 20 -- 'spikes/tier0n/cpux/lanes-ab.sh ~/.local/share/tier0n/data <out.jsonl> <commit>'
set -euo pipefail
data="${1:?usage: lanes-ab.sh <data dir> <out.jsonl> <commit>}"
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
bad=0
"$B" lanecheck "$data/F-lanes.pdl" --scales 1,2 --threads 0 2>&1 | tag lanecheck || bad=1
"$B" lanecheck "$data/S-60k.pdl" --frames 0,4 --scales 1,2 --threads 0 2>&1 | tag lanecheck || bad=1
"$B" lanecheck "$data/W-illus-flat.pdl" --every 10 --scales 1,2 --threads 0 2>&1 | tag lanecheck || bad=1
for c in "S-60k 1" "W-illus-flat 6" "F-lanes 1" "G2-denorm-fuzz 2" "F-axis 1" "F-coverage 1"; do
  set -- $c
  "$B" check "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,0 2>&1 | tag check || bad=1
done
[[ $bad == 0 ]] || { echo "lanes-ab: a check differs; no A/B" >&2; exit 1; }
for round in 1 2; do
  for k in neon1 neon2; do
    for c in "S-60k 1" "W-illus-flat 6"; do
      set -- $c
      CPUX_LANES=$k "$B" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,0 --repeat 3 --arms c0,kept 2>&1 | tag "ab-$k"
    done
  done
done
echo "lanes-ab: done" >&2
