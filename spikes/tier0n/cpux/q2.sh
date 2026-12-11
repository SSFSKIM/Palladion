#!/usr/bin/env bash
# CPUX's Q2: what mask pixels cost, and what 32 or 16 samples or no masks buy (notes/cpux.md, "Q2").
# From the checkout root, inside tools/env:
#   spikes/tier0n/cpux/q2.sh <data dir> <out dir> <commit> <section>...
# Sections, run in the order given:
#   time   C0+, the 64-sample build and the three variants, to the kept form, arms interleaved frame by frame, two
#          rounds. With Q2_TIMED=1 it is the timed part: run under tools/measure (re-exec'd with CPUX_INNER=1), started
#          only once the one-minute load falls to Q2_LOAD_MAX (3) within Q2_LOAD_WAIT_S (120 s), else exit 75 at once
#          (nothing after it runs); its rows carry untimed=false.
#   check  the 64-sample build against G2's model (and its kept form); the variants' renders hashed (hashes.txt), to
#          compare across hosts and lane kernels
#   share  tier0n-cpux-prof's phase counters on the 64-sample build: mask pixels' core-ms beside the frame, and mask
#          records by reason (n_mask_complex, n_mask_over64, n_mask_long; the rest failed the chain test)
#   fd15   FD15's four fixtures, frames 0-3, 1080p and 4K, through judge_fixtures.py and the shim, once per variant
# Every row carries the host (Q2_HOST, default palladion-cpu), the commit, the section, the boot session
# (uptime_token), untimed, and the one-minute load when written (load_1m); time and share rows also carry the tool's
# load_start / load and foreign_cores / self_cores / ncpu. Q2_THREADS: thread counts (default 1,0: one and all).
# Q2_DRY=1: a plumbing check (one frame, one repeat, one round, two check files).
# The mini's timed row, build first, in one timed gate hold:
#   tools/gate hold mac --timed --timeout 25 -- '<build>; Q2_HOST=mini Q2_THREADS=1,10 Q2_TIMED=1
#     spikes/tier0n/cpux/q2.sh ~/.local/share/tier0n/data ~/.local/share/tier0n-cpux/q2 <commit> time check share'
set -euo pipefail
data="${1:?usage: q2.sh <data dir> <out dir> <commit> <section>...}"
out="${2:?}"
commit="${3:?}"
shift 3
mkdir -p "$out"
B="$PWD/build/release/bin"
host="${Q2_HOST:-palladion-cpu}"
thr="${Q2_THREADS:-1,0}"
all="${thr##*,}"  # the last count: kept and the renders run at it
timed="${Q2_TIMED:-0}"
dry="${Q2_DRY:-0}"
if [[ "$(uname -s)" == Darwin ]]; then token=$(sysctl -n kern.bootsessionuuid); else token=$(cat /proc/sys/kernel/random/boot_id); fi
load1() { python3 -c 'import os; print(os.getloadavg()[0])'; }
# tag SECTION UNTIMED: the tool's JSON lines, tagged, to q2.jsonl and stdout; other lines to stderr
tag() {
  python3 -c '
import json, os, sys
commit, sec, host, token, untimed = sys.argv[1:6]
for l in sys.stdin:
    if not l.startswith("{"):
        sys.stderr.write(l); continue
    j = json.loads(l)
    j.update(host=host, commit=commit, section=sec, uptime_token=token, untimed=untimed == "1",
             load_1m=os.getloadavg()[0])
    if os.environ.get("Q2_DRY") == "1":
        j["dry"] = True
    print(json.dumps(j), flush=True)
' "$commit" "$1" "$host" "$token" "$2" | tee -a "$out/q2.jsonl"
}
if [[ "$dry" == 1 ]]; then
  sel_s60k=(--frames 0) sel_wif=(--frames 30) rep=1 rounds=1
  checks=("F-lanes 1" "F-coverage 1")
else
  sel_s60k=(--every 1) sel_wif=(--every 6) rep=3 rounds=2
  checks=("S-60k 1" "W-illus-flat 6" "F-lanes 1" "G2-denorm-fuzz 2" "F-coverage 1" "F-axis 1")
fi
renders=("F-lanes 0 1" "S-60k 0 2" "W-illus-flat 30 1" "F-abut-white 2 2")

# the timing rounds (under tools/measure when timed)
time_rows() {
  local u=1
  [[ "$timed" == 1 ]] && u=0
  for round in $(seq "$rounds"); do
    "$B/tier0n-cpux" time "$data/S-60k.pdl" "${sel_s60k[@]}" --scales 1,2 --threads "$thr" --repeat "$rep" \
      --arms c0,kept,kept_s32,kept_s16,kept_nm 2>&1 | tag "time-$round" "$u"
    "$B/tier0n-cpux" time "$data/W-illus-flat.pdl" "${sel_wif[@]}" --scales 1,2 --threads "$thr" --repeat "$rep" \
      --arms c0,kept,kept_s32,kept_s16,kept_nm 2>&1 | tag "time-$round" "$u"
    echo "q2: time round $round done, load $(load1)" >&2
  done
}
if [[ "${CPUX_INNER:-}" == 1 ]]; then  # the timed part, inside tools/measure
  max="${Q2_LOAD_MAX:-3}"
  wait_s="${Q2_LOAD_WAIT_S:-120}"
  t0=$(date +%s)
  while :; do
    l=$(load1)
    awk -v l="$l" -v m="$max" 'BEGIN{exit !(l <= m)}' && break
    if (( $(date +%s) - t0 >= wait_s )); then
      echo "q2: one-minute load $l stayed above $max for $wait_s s; not starting" >&2
      exit 75
    fi
    sleep 10
  done
  echo "q2: timing starts at load $(load1)" >&2
  time_rows
  exit 0
fi

for sec in "$@"; do
  case "$sec" in
  time)
    if [[ "$timed" == 1 ]]; then
      rc=0
      CPUX_INNER=1 "$PWD/tools/measure" "$0" "$data" "$out" "$commit" time || rc=$?
      if [[ $rc != 0 ]]; then
        echo "q2: the timed section exited $rc; stopping" >&2
        exit "$rc"
      fi
    else
      time_rows
    fi
    ;;
  check)
    for c in "${checks[@]}"; do
      set -- $c
      "$B/tier0n-cpux" check "$data/$1.pdl" --every "$2" --scales 1,2 --threads "$thr" 2>&1 | tag check 1
    done
    for c in "S-60k 1" "W-illus-flat 6"; do
      set -- $c
      [[ "$dry" == 1 ]] && set -- "$1" 8
      "$B/tier0n-cpux" kept "$data/$1.pdl" --every "$2" --scales 1,2 --threads "$all" 2>&1 | tail -1 | tag kept 1
    done
    : > "$out/hashes.txt"
    for v in 64 s32 s16 nm; do
      for r in "${renders[@]}"; do
        set -- $r
        "$B/tier0n-cpux" render "$data/$1.pdl" "$2" "$3" "$out/x.rgba" --variant "$v" --threads "$all"
        h=$( (sha1sum "$out/x.rgba" 2>/dev/null || shasum "$out/x.rgba") | cut -c1-16)
        echo "$v $1 $2 $3 $h" >> "$out/hashes.txt"
      done
    done
    rm -f "$out/x.rgba"
    ;;
  share)
    for c in S-60k W-illus-flat; do
      if [[ $c == S-60k ]]; then sel=("${sel_s60k[@]}"); else sel=("${sel_wif[@]}"); fi
      "$B/tier0n-cpux-prof" time "$data/$c.pdl" "${sel[@]}" --scales 1,2 --threads "$thr" --repeat "$rep" --arms kept 2>&1 | tag share 1
      "$B/tier0n-cpux" time "$data/$c.pdl" "${sel[@]}" --scales 1,2 --threads "$thr" --repeat "$rep" --arms kept 2>&1 | tag share-plain 1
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
echo "q2: done, load $(load1)" >&2
