#!/usr/bin/env bash
# The Metal strip resolve's correctness batch on the mini (untimed): every variant against production's CPU mirror
# (h1mtl check's stated rule), identical output at wide-tile widths 8 and 64, run-to-run identity over shuffled
# repeats, and the paint-only class through geometry reuse. From the checkout root, inside tools/env:
#   spikes/tier0n/h1/metal/check-mini.sh <data dir> <out.jsonl>
# Prints only the per-run summaries and any failure; every line goes to <out.jsonl>. Exit 1 on any failure.
set -uo pipefail
data="${1:?usage: check-mini.sh <data dir> <out.jsonl>}"
out="${2:?usage: check-mini.sh <data dir> <out.jsonl>}"
bin=build/release/bin/h1mtl
fail=0
c() {
  local w=$1
  shift
  echo "== $w $*" | tee -a "$out"
  "$bin" check "$data/$w.pdl" --wides 8,64 "$@" | tee -a "$out" |
    grep -E '"summary"|"identity"|"reuse"|"worse": [1-9]|"bs_diff": [1-9]'
  [[ ${PIPESTATUS[0]} == 0 ]] || { fail=1; echo "!! $w failed" | tee -a "$out"; }
}
for f in F-abut-white F-abut-color F-axis F-coverage; do c "$f" --frames all --scales 1,2; done
c W-math --frames every:4 --scales 1,2
c W-math --frames every:12 --scales 1,2 --repeat 10
c W-illus-flat --frames every:6 --scales 1,2
c W-illus-flat --frames every:24 --scales 1,2 --repeat 3
c S-60k --frames all --scales 1 --repeat 2
c W-math-paint-zero --frames all --scales 1,2 --reuse --repeat 3
c W-math-paint --frames every:4 --scales 1,2 --reuse
c W-illus-flat-paint-zero --frames all --scales 1,2 --reuse --repeat 1
c W-illus-flat-paint --frames every:6 --scales 1 --reuse
c S-60k-paint --frames all --scales 1 --reuse
echo "check-mini: $([[ $fail == 0 ]] && echo PASS || echo FAIL)" | tee -a "$out"
exit $fail
