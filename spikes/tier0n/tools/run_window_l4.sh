#!/usr/bin/env bash
# The lead's L4 timed turn: each workstream's timed batch in turn, from its own worktree's checkout on the L4
# (each takes the measurement lock itself), results copied back to ~/.local/share/tier0n/results/ on this Mac.
# Every L4 process runs under the hold the caller took. Run from the lead worktree's root:
#   spikes/tier0n/tools/run_window_l4.sh <cpu commit> [sections...]   (sections: cpu g1 h1 s1; default all)
set -euo pipefail
cpu_commit="${1:?usage: run_window_l4.sh <cpu commit> [cpu g1 h1 s1]}"; shift
sections="${*:-cpu g1 h1 s1}"
root=/Users/new/Developer/GitHub/Palladion/.claude/worktrees
stamp=$(date -u +%Y%m%dT%H%MZ)
res=~/.local/share/tier0n/results; mkdir -p "$res"
gpu_check() {  # before a section: wait (up to 10 min) until no process holds the GPU; after: record who does
  local i
  for i in $(seq 40); do
    apps=$(ssh palladion-l4 'nvidia-smi --query-compute-apps=pid,name --format=csv,noheader; echo "load $(cut -d" " -f1-3 /proc/loadavg)"')
    echo "$apps" | sed "s/^/== gpu $1 $(date -u +%H:%M:%SZ): /"
    [[ "$1" == after ]] && return 0
    echo "$apps" | grep -qv '^load' || return 0
    sleep 15
  done
}
run() {  # name, worktree, command line
  gpu_check before
  echo "== $1 start $(date -u +%H:%M:%SZ)"
  (cd "$root/$2" && tools/on l4 --no-sync "$3") || echo "== $1 FAILED ($?)"
  scp -q "palladion-l4:c1/$2/tier0n-$1-l4-$stamp.jsonl" "$res/" || echo "== $1 no output"
  echo "== $1 end $(date -u +%H:%M:%SZ)"
  gpu_check after
}
for s in $sections; do
  case $s in
    cpu) run cpu spike-tier0n-cpu "spikes/tier0n/cpu/timed.sh ~/.local/share/tier0n/data tier0n-cpu-l4-$stamp.jsonl $cpu_commit" ;;
    g1)  run g1 spike-tier0n-g1 "spikes/tier0n/g1/timed.sh ~/.local/share/tier0n/data tier0n-g1-l4-$stamp.jsonl" ;;
    h1)  run h1 spike-tier0n-h1 "spikes/tier0n/h1/timed.sh ~/.local/share/tier0n/data tier0n-h1-l4-$stamp.jsonl trim" ;;
    s1)  (cd "$root/spike-tier0-native" && tools/on l4 --commit "$(git rev-parse --short HEAD)" true); run s1 spike-tier0-native "spikes/tier0n/tools/s1_compositor_l4.sh ~/.local/share/tier0n/data > tier0n-s1-l4-$stamp.jsonl" ;;
  esac
done
ls -la "$res" | tail -6
