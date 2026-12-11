#!/usr/bin/env bash
# CPUX's phase comparison (untimed): C0+ beside the executor per phase on the same frames (time rows carry c0_* and
# kept_* stages), the executor's phase counters (tier0n-cpux-prof), and on macOS a sampled profile of each arm at one
# thread on S-60k 1080p. From the checkout root, on the mini under a gate hold:
#   tools/gate hold mac --timeout 20 -- 'spikes/tier0n/cpux/phases.sh ~/.local/share/tier0n/data <out dir> <commit>'
# Rows go to <out dir>/phases.jsonl and stdout, each with the host, the commit and the one-minute load.
set -euo pipefail
data="${1:?usage: phases.sh <data dir> <out dir> <commit>}"
out="${2:?}"
commit="${3:?}"
mkdir -p "$out"
B=build/release/bin
host="${PHASES_HOST:-mini}"
tag() {
  python3 -c '
import json, os, sys
commit, sec, host = sys.argv[1:4]
for l in sys.stdin:
    if not l.startswith("{"): continue
    j = json.loads(l)
    j.update(host=host, commit=commit, section=sec, untimed=True, load_1m=os.getloadavg()[0])
    print(json.dumps(j), flush=True)
' "$commit" "$1" "$host" | tee -a "$out/phases.jsonl"
}
for w in "S-60k 1" "W-illus-flat 6"; do
  set -- $w
  "$B/tier0n-cpux" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,0 --repeat 3 --arms c0,kept 2>&1 | tag time
  "$B/tier0n-cpux-prof" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1 --repeat 3 --arms kept 2>&1 | tag prof
done
if command -v sample >/dev/null; then
  for arm in kept c0; do
    "$B/tier0n-cpux" time "$data/S-60k.pdl" --every 1 --scales 1 --threads 1 --repeat 200 --arms "$arm" >/dev/null 2>&1 &
    pid=$!
    sleep 3
    sample "$pid" 10 -file "$out/sample-S-60k-1080p-t1-$arm.txt" >/dev/null 2>&1 || echo "phases: sample $arm failed" >&2
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  done
fi
echo "phases: done, load $(python3 -c 'import os; print(os.getloadavg()[0])')" >&2
