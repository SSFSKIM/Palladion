#!/usr/bin/env bash
# CPUX's Q2 (untimed): what mask pixels cost, and what 32 or 16 samples or no masks buy (notes/cpux.md, "Q2").
# From the checkout root, inside tools/env:
#   spikes/tier0n/cpux/q2.sh <data dir> <out dir> <commit> <section>...
# Sections:
#   check  the 64-sample build against G2's model (and its kept form); the variants' renders hashed (hashes.txt), to
#          compare across hosts and lane kernels
#   share  tier0n-cpux-prof's phase counters on the 64-sample build: mask pixels' core-ms beside the frame
#   time   C0+, the 64-sample build and the three variants, to the kept form, arms interleaved frame by frame, twice
#   fd15   FD15's four fixtures, frames 0-3, 1080p and 4K, through judge_fixtures.py and the shim, once per variant
# Q2_HOST names the host in the rows (default palladion-cpu); Q2_THREADS the thread counts (default 1,0: one and all).
set -euo pipefail
data="${1:?usage: q2.sh <data dir> <out dir> <commit> <section>...}"
out="${2:?}"
commit="${3:?}"
shift 3
mkdir -p "$out"
B="$PWD/build/release/bin"
host="${Q2_HOST:-palladion-cpu}"
thr="${Q2_THREADS:-1,0}"
tag() {
  python3 -c '
import json, os, sys
commit, sec, host = sys.argv[1:4]
for l in sys.stdin:
    if not l.startswith("{"):
        sys.stderr.write(l); continue
    j = json.loads(l)
    j.update(host=host, commit=commit, section=sec, untimed=True, load_1m=os.getloadavg()[0])
    print(json.dumps(j), flush=True)
' "$commit" "$1" "$host" | tee -a "$out/q2.jsonl"
}
renders=("F-lanes 0 1" "S-60k 0 2" "W-illus-flat 30 1" "F-abut-white 2 2")
for sec in "$@"; do
  case "$sec" in
  check)
    for c in "S-60k 1" "W-illus-flat 6" "F-lanes 1" "G2-denorm-fuzz 2" "F-coverage 1" "F-axis 1"; do
      set -- $c
      "$B/tier0n-cpux" check "$data/$1.pdl" --every "$2" --scales 1,2 --threads "$thr" 2>&1 | tag check
    done
    for c in "S-60k 1" "W-illus-flat 6"; do
      set -- $c
      "$B/tier0n-cpux" kept "$data/$1.pdl" --every "$2" --scales 1,2 --threads 0 2>&1 | tail -1 | tag kept
    done
    : > "$out/hashes.txt"
    for v in 64 s32 s16 nm; do
      for r in "${renders[@]}"; do
        set -- $r
        "$B/tier0n-cpux" render "$data/$1.pdl" "$2" "$3" "$out/x.rgba" --variant "$v" --threads 0
        h=$( (sha1sum "$out/x.rgba" 2>/dev/null || shasum "$out/x.rgba") | cut -c1-16)
        echo "$v $1 $2 $3 $h" >> "$out/hashes.txt"
      done
    done
    rm -f "$out/x.rgba"
    ;;
  share)
    for c in "S-60k 1" "W-illus-flat 6"; do
      set -- $c
      "$B/tier0n-cpux-prof" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads "$thr" --repeat 3 --arms kept 2>&1 | tag share
      "$B/tier0n-cpux" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads "$thr" --repeat 3 --arms kept 2>&1 | tag share-plain
    done
    ;;
  time)
    for round in 1 2; do
      for c in "S-60k 1" "W-illus-flat 6"; do
        set -- $c
        "$B/tier0n-cpux" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads "$thr" --repeat 3 \
          --arms c0,kept,kept_s32,kept_s16,kept_nm 2>&1 | tag "time-$round"
      done
    done
    ;;
  fd15)
    jb="$out/judge-bin"
    spikes/tier0n/common/tools/judge_bin.sh "$B" "$jb"
    for v in 64 s32 s16 nm; do
      TIER0N_CANDIDATE="$B/tier0n-cpux render {pdl} {frame} {scale} {out} --variant $v --threads {threads}" \
        python3 perf/tools/pdl/judge_fixtures.py --bin "$jb" --modes hybrid64 --threads "${Q2_FD15_THREADS:-0}" \
        --json "$out/fd15-$v.json" > "$out/fd15-$v.txt" 2>&1 || echo "q2: fd15 $v exit $?" >&2
      tail -8 "$out/fd15-$v.txt" >&2
    done
    ;;
  *) echo "q2: unknown section $sec" >&2; exit 2 ;;
  esac
done
echo "q2: done, load $(python3 -c 'import os; print(os.getloadavg()[0])')" >&2
