#!/usr/bin/env bash
# G2's correctness battery (untimed): the GPU against the CPU model byte for byte (RGBA8 and b_s halves), every line
# must end "N of N frames identical". From the checkout root on the GPU host, under tools/measure:
#   spikes/tier0n/g2/checks.sh <data dir> [quick]
# G2_ARGS is passed to every check (`--backend metal` on the mini). Stops at the first failure.
set -euo pipefail
D="${1:?usage: checks.sh <data dir> [quick]}"
quick="${2:-}"
B=${G2_BIN:-build/release/bin/tier0n-g2}
read -r -a extra <<< "${G2_ARGS:-}"
T=$(command -v timeout || command -v gtimeout || true)
run() {  # label, then check's arguments
  local label="$1"; shift
  local s=$(date +%s) line
  line=$(${T:+$T 1800} "$B" check "$@" ${extra[@]+"${extra[@]}"} 2>&1 | tail -1) || true
  echo "$label: $line [$(( $(date +%s) - s )) s]"
  [[ "$line" =~ ^([0-9]+)\ of\ ([0-9]+)\ frames\ identical && "${BASH_REMATCH[1]}" == "${BASH_REMATCH[2]}" ]] ||
    { echo "FAILED: $label"; exit 1; }
}
for f in F-abut-color F-abut-white F-axis F-coverage; do run "$f" "$D/$f.pdl" --frames all --scales 1,2; done
for z in V0a V0b V1 V2; do run "Z-$z" "$D/Z-$z.pdl"; done
# the denormal rules (src/denorm.h): the directed cases and the fuzz arm, generated into the data dir when missing
G=$(dirname "$0")/tools/gen_denorm.py
[[ -f "$D/G2-denorm.pdl" ]] || python3 "$G" directed "$D/G2-denorm.pdl" >/dev/null
[[ -f "$D/G2-denorm-fuzz.pdl" ]] || python3 "$G" fuzz "$D/G2-denorm-fuzz.pdl" 1 24 >/dev/null
run "G2-denorm (directed)" "$D/G2-denorm.pdl" --frames all --scales 1,2
run "G2-denorm-fuzz (seed 1)" "$D/G2-denorm-fuzz.pdl" --frames all --scales 1,2
run "S-60k 1080p then 4K" "$D/S-60k.pdl" --frames all --scales 1,2
run "W-math every 4th" "$D/W-math.pdl" --frames every:4 --scales 1,2
run "W-illus-flat every 6th" "$D/W-illus-flat.pdl" --frames every:6 --scales 1,2
for w in W-math-paint W-math-move W-illus-flat-paint W-illus-flat-move S-60k-paint S-60k-move; do
  run "$w" "$D/$w.pdl" --frames every:4 --scales 1
done
[[ "$quick" == quick ]] && exit 0
run "W-math all" "$D/W-math.pdl" --frames all --scales 1,2
run "W-math x5 shuffled b1" "$D/W-math.pdl" --frames every:3 --scales 1,2 --repeat 5 --shuffle 7
run "W-math x3 shuffled b8" "$D/W-math.pdl" --frames every:3 --scales 1,2 --repeat 3 --shuffle 11 --batch 8
run "W-math x3 shuffled b32" "$D/W-math.pdl" --frames every:3 --scales 1,2 --repeat 3 --shuffle 13 --batch 32
run "S-60k x5 shuffled b4" "$D/S-60k.pdl" --frames all --scales 1,2 --repeat 5 --shuffle 3 --batch 4
run "W-illus-flat every 6th x3 b8" "$D/W-illus-flat.pdl" --frames every:6 --scales 1,2 --repeat 3 --shuffle 9 --batch 8
echo "all checks identical"
