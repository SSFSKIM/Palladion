#!/usr/bin/env bash
# The freedom ledger's R1 on the L4: G1 at one commit under FXP's rule and under production's (fp64) rule, each a
# timed.sh batch (one tools/measure call), from this worktree's L4 checkout as it stands (no sync). The GPU must hold
# no other process before each batch (waits up to 10 min); who holds it is recorded before and after. Results are
# copied to ~/.local/share/tier0n/results/ on this Mac. Run from the worktree root under the caller's L4 hold:
#   spikes/tier0n/tools/r1_timed_l4.sh
set -euo pipefail
wt=$(basename "$(pwd)")
stamp=$(date -u +%Y%m%dT%H%MZ)
res=~/.local/share/tier0n/results; mkdir -p "$res"
gpu_check() {
  local i
  for i in $(seq 40); do
    apps=$(ssh palladion-l4 'nvidia-smi --query-compute-apps=pid,name --format=csv,noheader; echo "load $(cut -d" " -f1-3 /proc/loadavg)"; echo "sync $(cat ~/c1/'"$wt"'/.pld-sync-commit)"')
    echo "$apps" | sed "s/^/== gpu $1 $(date -u +%H:%M:%SZ): /"
    [[ "$1" == after ]] && return 0
    echo "$apps" | grep -qv '^load\|^sync' || return 0
    sleep 15
  done
}
for rule in fxp fp64; do
  args=""; [[ $rule == fxp ]] && args='G1_ARGS="--rule fxp" '
  out="tier0n-g1-$rule-l4-$stamp.jsonl"
  gpu_check before
  echo "== $rule start $(date -u +%H:%M:%SZ)"
  tools/on l4 --no-sync "${args}spikes/tier0n/g1/timed.sh ~/.local/share/tier0n/data $out" || echo "== $rule FAILED ($?)"
  scp -q "palladion-l4:c1/$wt/$out" "$res/" || echo "== $rule no output"
  echo "== $rule end $(date -u +%H:%M:%SZ)"
  gpu_check after
done
