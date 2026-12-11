#!/usr/bin/env bash
# The retake of spike A's Metal rows on the mini (the first take ran at load 5.5-10): production as built with its
# resolve at wide-tile widths 64 and 8, the resolves of production's strips that the verdict turns on (cs8b, y5b,
# tile), and C0+'s per-stage and frame-class rows, with the same binaries as the first take so the two compare.
# One tools/measure call inside one timed gate hold, from the lead's checkout root on the mini:
#   tools/gate hold mac --timed --timeout 20 -- 'spikes/tier0n/tools/timed_mini_rerun.sh ~/.local/share/tier0n/data <out.jsonl>'
# Refuses to start (exit 75) unless the one-minute load falls to 3 or below within 120 s of taking the lock; every
# JSON line carries the one-minute load read when the line was written (load_1m) and the first take's fields.
# Binaries: ~/c1/spike-tier0n-h1 (h1mtl and production's pld-tier0-gpu, built at 9c178d53f) and ~/c1/spike-tier0n-cpu
# (tier0n-cpu-bench and tier0n-cpu-frames, the e022514c5 binaries of the first take). About 5 minutes.
set -euo pipefail
data="${1:?usage: timed_mini_rerun.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed_mini_rerun.sh <data dir> <out.jsonl>}"
if [[ "${RERUN_INNER:-}" != 1 ]]; then
  RERUN_INNER=1 exec tools/measure "$0" "$data" "$out"
fi
load1() { sysctl -n vm.loadavg | awk '{print $2}'; }
for i in $(seq 13); do
  l=$(load1)
  awk -v l="$l" 'BEGIN{exit !(l <= 3)}' && break
  [[ $i == 13 ]] && { echo "timed_mini_rerun: one-minute load $l stayed above 3 for 120 s; not starting" >&2; exit 75; }
  sleep 10
done
echo "timed_mini_rerun: starting at load $(load1)" >&2
h1=~/c1/spike-tier0n-h1/build/release/bin
cpu=~/c1/spike-tier0n-cpu/build/release/bin
for b in "$h1/h1mtl" "$h1/pld-tier0-gpu" "$cpu/tier0n-cpu-bench" "$cpu/tier0n-cpu-frames"; do
  [[ -x "$b" ]] || { echo "timed_mini_rerun: missing $b" >&2; exit 2; }
done
for w in W-math W-illus-flat S-60k W-math-paint W-illus-flat-paint; do
  [[ -f "$data/$w.pdl" ]] || { echo "timed_mini_rerun: missing $data/$w.pdl" >&2; exit 2; }
done
boot=$(sysctl -n kern.bootsessionuuid)
full=$(sysctl -n hw.ncpu)
# tag WS SECTION COMMIT: every JSON line gets ws, section, commit, the boot session and the load now; others to stderr
tag() {
  python3 -c '
import json, subprocess, sys
ws, sec, commit, token = sys.argv[1:5]
for l in sys.stdin:
    l = l.strip()
    if not l.startswith("{"):
        print(l, file=sys.stderr); continue
    j = json.loads(l)
    j["ws"] = ws; j["section"] = sec; j["commit"] = commit; j["uptime_token"] = token; j["take"] = 2
    j["load_1m"] = float(subprocess.run(["sysctl", "-n", "vm.loadavg"], capture_output=True, text=True).stdout.split()[1])
    print(json.dumps(j), flush=True)
' "$1" "$2" "$3" "$boot" | tee -a "$out"
}
t0=$(date +%s)
mark() { echo "timed_mini_rerun: $1 at +$(( $(date +%s) - t0 )) s, load $(load1)" >&2; }
cases=("W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2" "S-60k 1")

# 1 production as built (strips, writeBuffer, resolve to Y5, pipelined) at widths 64 (its default) and 8
for c in "${cases[@]}"; do
  set -- $c
  "$h1/pld-tier0-gpu" replay "$data/$1.pdl" --backend metal --modes hybrid64 --widths 8,64 --scales "$2" --threads 0 \
    --slots 3 --sustain 20 --samples 12 2>&1 | tag h1 "production-metal $1" 9c178d53f || echo "timed_mini_rerun: production $c failed" >&2
done
mark "1 production"

# 2 resolves of production's strips: compute to the final colour, compute to Y5, tile memory
for c in "${cases[@]}"; do
  set -- $c
  "$h1/h1mtl" replay "$data/$1.pdl" --workload "$1" --scales "$2" --frames all --variants cs8b,y5b,tile --wides 8,64 \
    --threads 0 --slots 3 --sustain 20 --samples 12 --commit 9c178d53f --token "$boot" 2>&1 | tag h1 resolves 9c178d53f || echo "timed_mini_rerun: resolves $c failed" >&2
done
mark "2 resolves"

# 3 C0+'s per-stage rows and 4 its frame classes, as the first take's sections 2 and 4 (mini set)
for c in "W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2"; do
  set -- $c
  case "$1" in W-math) every=4 ;; *) every=8 ;; esac
  threads="$full"; [[ "$2" == 1 ]] && threads="1,8,$full"
  "$cpu/tier0n-cpu-bench" "$data/$1.pdl" --name "$1" --scales "$2" --threads "$threads" --every "$every" --repeat 3 \
    --builders prof,fast --check 2>&1 | tag cpu stages e022514c5 || echo "timed_mini_rerun: stages $c failed" >&2
done
mark "3 stages"
for c in "W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2"; do
  set -- $c
  for b in --production "" --content; do
    "$cpu/tier0n-cpu-frames" classes "$data/$1.pdl" "$data/$1-paint.pdl" --scale "$2" $b --threads "$full" \
      --repeat 12 2>&1 | tag cpu classes e022514c5 || echo "timed_mini_rerun: classes $c $b failed" >&2
  done
done
mark "4 classes"
