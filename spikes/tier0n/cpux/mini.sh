#!/usr/bin/env bash
# CPUX's mini row (CPU only, no GPU program), sizing the Mac's mixed mode: the CPU executor up to the join, its
# coverage emitted in G2's stored kept form (the arm "kept": coverage, then the stored form written), beside C0+'s
# strip builder ("c0"), arms interleaved frame by frame, at 1 thread and 10 (the mini's full count), at 1080p and 4K,
# on W-math, W-illus-flat and S-60k. One tools/measure call inside one timed gate hold, from the checkout root:
#   tools/gate hold mac --timed --timeout 20 -- 'spikes/tier0n/cpux/mini.sh ~/.local/share/tier0n/data <out.jsonl> <commit>'
# Refuses to start (exit 75) unless the one-minute load falls to 3 or below within 120 s. Every JSON line carries the
# host, the commit, the boot session, the tool's one-minute loads at the row's start and end (load_start, load), the CPU
# other processes used over the row in cores (foreign_cores: the machine's busy CPU time less ours; self_cores, ncpu) and
# the load when the line was written (load_1m). After the timing, an untimed check that the stored form equals G2's
# model's on sampled frames. Binary: build/release/bin/tier0n-cpux, built on the mini (gate hold, -j 4).
set -euo pipefail
data="${1:?usage: mini.sh <data dir> <out.jsonl> <commit>}"
out="${2:?usage: mini.sh <data dir> <out.jsonl> <commit>}"
commit="${3:-unknown}"
if [[ "${CPUX_INNER:-}" != 1 ]]; then
  CPUX_INNER=1 exec tools/measure "$0" "$data" "$out" "$commit"
fi
load1() { sysctl -n vm.loadavg | awk '{print $2}'; }
for i in $(seq 13); do
  l=$(load1)
  awk -v l="$l" 'BEGIN{exit !(l <= 3)}' && break
  [[ $i == 13 ]] && { echo "cpux mini: one-minute load $l stayed above 3 for 120 s; not starting" >&2; exit 75; }
  sleep 10
done
echo "cpux mini: starting at load $(load1)" >&2
bin=build/release/bin/tier0n-cpux
[[ -x "$bin" ]] || { echo "cpux mini: missing $bin" >&2; exit 2; }
for w in W-math W-illus-flat S-60k; do
  [[ -f "$data/$w.pdl" ]] || { echo "cpux mini: missing $data/$w.pdl" >&2; exit 2; }
done
boot=$(sysctl -n kern.bootsessionuuid)
tag() {
  python3 -c '
import json, subprocess, sys
sec, commit, token = sys.argv[1:4]
for l in sys.stdin:
    l = l.strip()
    if not l.startswith("{"):
        print(l, file=sys.stderr); continue
    j = json.loads(l)
    j.update(host="mini", section=sec, commit=commit, uptime_token=token, untimed=sec != "time")
    j["load_1m"] = float(subprocess.run(["sysctl", "-n", "vm.loadavg"], capture_output=True, text=True).stdout.split()[1])
    print(json.dumps(j), flush=True)
' "$1" "$commit" "$boot" | tee -a "$out"
}
t0=$(date +%s)
mark() { echo "cpux mini: $1 at +$(( $(date +%s) - t0 )) s, load $(load1)" >&2; }
# frames: W-math every 4th of 120, W-illus-flat every 4th of 60, S-60k all
for c in "W-math 4" "W-illus-flat 4" "S-60k 1"; do
  set -- $c
  "$bin" time "$data/$1.pdl" --every "$2" --scales 1,2 --threads 1,10 --repeat 5 --arms c0,kept 2>&1 | tag time ||
    echo "cpux mini: time $1 failed" >&2
  mark "time $1"
done
for c in "W-math 20" "W-illus-flat 20" "S-60k 4"; do
  set -- $c
  "$bin" kept "$data/$1.pdl" --every "$2" --scales 1,2 --threads 10 2>&1 | tail -1 | tag kept ||
    echo "cpux mini: kept $1 differs or failed" >&2
done
mark "kept check"
