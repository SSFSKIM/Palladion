#!/usr/bin/env bash
# G1's correctness battery on the L4 (untimed): every line must end "N of N frames identical". From the checkout root
# on the L4: spikes/tier0n/g1/checks.sh <data dir> [quick]. Stops at the first failure.
# G1_ARGS is passed to every check (`--rule fxp`: FXP's rule against FxpBuilder; on the mini `--backend metal
# --rule fxp`); the anchor checks, whose oracle is production's builder, run only under production's rule.
# Order: the overflow-and-grow path first (S-60k 1080p then 4K in one process), then production equality with
# overlays on every workload, the frame classes with reuse on and off, determinism (repeats, shuffles, batches),
# the per-frame regime, the wide-tile widths, the anchor form.
set -euo pipefail
D="${1:?usage: checks.sh <data dir> [quick]}"
quick="${2:-}"
B=${G1_BIN:-build/release/bin/tier0n-g1}
read -r -a extra <<< "${G1_ARGS:-}"
T=$(command -v timeout || command -v gtimeout || true)  # macOS may have neither: then no time limit
run() {  # label, then check's arguments
  local label="$1"; shift
  local s=$(date +%s) line
  line=$(${T:+$T 900} "$B" "$@" ${extra[@]+"${extra[@]}"} 2>&1 | tail -1) || true
  echo "$label: $line [$(( $(date +%s) - s )) s]"
  [[ "$line" =~ ^([0-9]+)\ of\ ([0-9]+)\ frames\ identical && "${BASH_REMATCH[1]}" == "${BASH_REMATCH[2]}" ]] ||
    [[ "$line" =~ ^anchor\ form.*:\ ([0-9]+)\ of\ ([0-9]+)\ frames && "${BASH_REMATCH[1]}" == "${BASH_REMATCH[2]}" ]] ||
    { echo "FAILED: $label"; exit 1; }
}
run "grow S-60k 1080p then 4K" check "$D/S-60k.pdl" --scales 1,2
run "W-math" check "$D/W-math.pdl" --frames all --scales 1,2 --resolve
run "W-illus-flat every 6th" check "$D/W-illus-flat.pdl" --frames every:6 --scales 1,2 --resolve
run "S-60k" check "$D/S-60k.pdl" --scales 1,2 --resolve
for f in F-abut-color F-abut-white F-axis F-coverage; do run "$f" check "$D/$f.pdl" --scales 1,2 --resolve; done
for z in V0a V0b V1 V2; do run "Z-$z" check "$D/Z-$z.pdl" --resolve; done
for w in W-math-paint W-math-paint-zero W-illus-flat-paint W-illus-flat-paint-zero S-60k-paint; do
  run "$w reuse" check "$D/$w.pdl" --scales 1,2 --resolve
  run "$w no reuse" check "$D/$w.pdl" --scales 1 --no-reuse
done
[[ "$quick" == quick ]] && exit 0
run "W-math x10 shuffled b1" check "$D/W-math.pdl" --scales 1,2 --resolve --repeat 10 --shuffle 7
run "W-math x3 shuffled b8" check "$D/W-math.pdl" --scales 1,2 --repeat 3 --shuffle 11 --batch 8
run "W-math x3 shuffled b32" check "$D/W-math.pdl" --scales 1,2 --repeat 3 --shuffle 13 --batch 32
run "W-math-paint-zero x10 b4" check "$D/W-math-paint-zero.pdl" --scales 1,2 --repeat 10 --shuffle 5 --batch 4
run "S-60k x5 shuffled" check "$D/S-60k.pdl" --scales 1,2 --repeat 5 --shuffle 3
run "W-illus-flat every 6th x5 b8" check "$D/W-illus-flat.pdl" --frames every:6 --scales 1,2 --repeat 5 --shuffle 9 --batch 8
run "per-frame regime W-math every 10th" check "$D/W-math.pdl" --frames every:10 --scales 1,2 --regime frame
run "per-frame regime S-60k" check "$D/S-60k.pdl" --scales 1 --regime frame
for w in 8 16 32; do run "wide $w" check "$D/W-math.pdl" --frames 0,60 --scales 1,2 --wide $w; done
if [[ "${G1_ARGS:-}" != *fxp* ]]; then
  run "anchor W-math" anchor "$D/W-math.pdl" --frames every:8 --scales 1,2 --anchor centre
  run "anchor Z-V0b" anchor "$D/Z-V0b.pdl" --anchor first --resolve
fi
echo "all checks identical"
