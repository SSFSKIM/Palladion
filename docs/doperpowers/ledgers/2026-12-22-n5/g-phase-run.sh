#!/usr/bin/env bash
# G's first run: where the prototype's fine pass (P6) spends its time. See g-dispatch.md, "Where the lanes go".
# Not before the overlay node is on main, and only on an L4 nobody else is using, in a slot its queue gives.
#
#   tools/measure g-phase-run.sh BIN DATA OUT.jsonl
#     BIN   tier0n-g2, built at 5bbf22547 (branch spike/tier0-native-g2)
#     DATA  the directory with W-illus-flat.pdl, W-illus-flat-paint.pdl and S-60k.pdl
#
# Each arm switches phases of P6 off (--knob), so its pixels are wrong on purpose and nothing reads them.
#   9       setup only: load and sort the entries, the opaque cut, the write
#   8       + the complexity marks
#   2       + B1 (corner windings) and the composite, no edge pixels
#   4       + A (segments x pixel rows); its edge pixels are found and dropped
#   0x1000  + B2 without the segment walk and sample tests: the queue, the arc test, exact area
#   0x2000  + the walk with 16 of the 64 samples
#   0       everything
#   1       everything without the complexity marks (edge pixels of two draws then take area)
# The chain from 9 to 0 gives each phase as "only up to this one". 0 less one arm gives "all minus this one", where a
# phase can go alone: 1, 0x1000. Taking A out (2) takes B2 with it. The profile rows are the second view of A, B1 and
# B2: cycles of thread 0 from barrier to barrier, in a kernel with counters, so their shares count and not their sum.
# Hold the clocks at maximum for the run. OUT.jsonl.clocks has them every 100 ms; arms at different clocks void it.
set -euo pipefail
[ $# -eq 3 ] || { sed -n '2,8p' "$0"; exit 2; }
bin=$1 data=$2 out=$3
for f in W-illus-flat W-illus-flat-paint S-60k; do [ -r "$data/$f.pdl" ] || { echo "missing $data/$f.pdl"; exit 2; }; done
[ ! -e "$out" ] || { echo "$out exists"; exit 2; }
sha=$(sha256sum "$bin" | cut -c1-16) token=$(cat /proc/sys/kernel/random/boot_id)
echo "bin $sha, $(date -u +%H:%M:%SZ)"
nvidia-smi --query-gpu=name,driver_version,clocks.sm,temperature.gpu --format=csv,noheader
nvidia-smi --query-compute-apps=pid,name --format=csv,noheader
: > "$out.clocks"
nvidia-smi --query-gpu=timestamp,pstate,clocks.sm,clocks.mem,pcie.link.gen.current,utilization.gpu \
  --format=csv,noheader,nounits -lms 100 >> "$out.clocks" &
sampler=$!
trap 'kill "$sampler" 2>/dev/null || true' EXIT
arm() {  # file frames knob round
  echo "$(date '+%Y/%m/%d %H:%M:%S.%3N'), arm $1 k$3 r$4" >> "$out.clocks"
  "$bin" time "$data/$1.pdl" --workload "$1/k$3/r$4" --scales 1,2 --frames "$2" --batch 1 --sustain 20 --cpu-reps 1 \
    --no-bs --commit "$sha" --token "$token" --knob "$3" >> "$out"
}
# Illustration first; the stress file last, so a short slot still answers the question.
for spec in "W-illus-flat every:6" "W-illus-flat-paint 1" "S-60k 0,4"; do
  read -r f fr <<< "$spec"
  for k in 0 9 8 2 4 0x1000 0x2000 1 0; do arm "$f" "$fr" "$k" 1; done
  for k in 0 1 0x2000 0x1000 4 2 8 9 0; do arm "$f" "$fr" "$k" 2; done
  "$bin" profile "$data/$f.pdl" --workload "$f/profile" --scales 1,2 --frames "${fr/every:6/0,24,48}" --no-bs >> "$out"
  echo "$f done, $(date -u +%H:%M:%SZ)"
done
kill -0 "$sampler" 2>/dev/null || { echo "the clock sampler stopped: void"; exit 1; }
echo "$(grep -c '^{' "$out") rows in $out"
echo "busy samples by memory clock:"; grep -v arm "$out.clocks" | awk -F', ' '$6 > 0 {n[$4]++} END {for (c in n) print c, n[c]}'
