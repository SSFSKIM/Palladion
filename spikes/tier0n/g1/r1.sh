#!/usr/bin/env bash
# R1 of the freedom ledger (G2 round): G1 as it stands under FXP's rule, on the L4. The untimed identity part, run
# from the checkout root on the L4 under tools/measure (so it never overlaps a timed run):
#   tools/measure spikes/tier0n/g1/r1.sh <data dir>
# 1. the selftest; 2. round four under production's rule (checks.sh, quick: the stages R1's binary shares);
# 3. FXP's rule against FxpBuilder (frac_bits 8, float32 setup) on every workload, with the shuffled repeats
# (checks.sh, full; the anchor checks, whose oracle is production's builder, are skipped under FXP).
# The timed rows are the lead's: G1_ARGS="--rule fxp" spikes/tier0n/g1/timed.sh <data dir> <out.jsonl> (variant
# g1-fxp-*), and the same without G1_ARGS (g1-fp64-*) at the same commit, so the two rules differ by the rule only.
set -euo pipefail
D="${1:?usage: r1.sh <data dir>}"
B=${G1_BIN:-build/release/bin/tier0n-g1}
S=${G1_SELFTEST:-build/release/bin/tier0n-gpu-selftest}
here=$(dirname "$0")
"$S" | tail -3
echo "== production's rule (round four), quick"
G1_ARGS= G1_BIN="$B" "$here/checks.sh" "$D" quick
echo "== FXP's rule against FxpBuilder, full"
G1_ARGS="--rule fxp" G1_BIN="$B" "$here/checks.sh" "$D"
echo "r1: all identical"
