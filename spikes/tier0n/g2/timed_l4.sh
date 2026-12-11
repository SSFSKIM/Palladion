#!/usr/bin/env bash
# G2's timed batch on the L4 (timed.sh), launched by the lead from this worktree's root on the coordinator's word:
#   spikes/tier0n/g2/timed_l4.sh [HOLD_MIN]
# One `tools/l4 hold` of HOLD_MIN minutes (default 5), released on exit whatever happens; the L4's checkout of this
# worktree synced to the commit the binary was built at (G2_COMMIT); the binary carried from palladion-cpu and its
# hash checked (G2_SHA, the first 16 hex digits; a mismatch runs nothing); then timed.sh, whose one `tools/measure`
# call holds the measurement lock for the batch. The rows land in the L4 checkout's
# spikes/tier0n/results/tier0n-g2-timed-l4-<UTC stamp>.jsonl and are copied to the same path here.
set -uo pipefail
C=${G2_COMMIT:-8c768d488}
SHA=${G2_SHA:-7c649d328e097626}
MIN=${1:-5}
wt=$(basename "$(pwd)")
out=spikes/tier0n/results/tier0n-g2-timed-l4-$(date -u +%H%MZ).jsonl
H=$(tools/l4 hold --for "${MIN}m" --reason "tier0n g2: timed.sh (timed)" 2>&1 | tail -1)
echo "== $(date -u +%H:%M:%SZ) hold $H"
trap 'tools/l4 release "$H" 2>&1 | tail -1; echo "== $(date -u +%H:%M:%SZ) released $H"' EXIT
tools/on palladion-l4 --commit "$C" 'cat .pld-sync-commit' 2>&1 | tail -1
scp -3 "palladion-cpu:c1/$wt/build/release/bin/tier0n-g2" "palladion-l4:c1/$wt/build/release/bin/" || exit 3
tools/on palladion-l4 --no-sync "s=\$(sha256sum build/release/bin/tier0n-g2 | cut -c1-16); echo \"bin \$s\";
  [ \"\$s\" = $SHA ] || { echo 'the binary is not the checked one: nothing run'; exit 3; }
  spikes/tier0n/g2/timed.sh ~/.local/share/tier0n/data $out" 2>&1
scp -q "palladion-l4:c1/$wt/$out" "$out" && echo "== rows: $(grep -c '^{' "$out") in $out"
