#!/usr/bin/env bash
# CPUX's W-math row (CPU only, no GPU program): C0+'s strip builder against the CPU executor of G2's function, at 1 and
# the host's full thread count, at 1080p and 4K, arms interleaved frame by frame. Run by the lead in a window it asked
# for, from the checkout root inside tools/env:
#   tools/on l4 --no-sync 'spikes/tier0n/cpux/wmath.sh <data dir> <out.jsonl> <commit>'
# One tools/measure call holds the measurement lock for the whole batch. Every line carries the host alias, the
# uptime token (the kernel's boot id), the commit, the one-minute loads at the row's start and end (load_start,
# load), and the CPU other processes used over the row, in cores (foreign_cores: the machine's busy CPU time less ours).
set -euo pipefail
data="${1:?usage: wmath.sh <data dir> <out.jsonl> <commit>}"
out="${2:?usage: wmath.sh <data dir> <out.jsonl> <commit>}"
commit="${3:-unknown}"
if [[ "${CPUX_INNER:-}" != 1 ]]; then
  CPUX_INNER=1 exec tools/measure "$0" "$data" "$out" "$commit"
fi
bin=build/release/bin
token=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || sysctl -n kern.boottime | sed 's/[^0-9]*\([0-9]*\).*/\1/')
full=$(nproc 2>/dev/null || sysctl -n hw.ncpu)
host=${CPUX_HOST:-palladion-l4}
uptime >&2
# byte equality with G2's model first (every 10th frame, both scales), then the timing
"$bin/tier0n-cpux" check "$data/W-math.pdl" --every 10 --scales 1,2 --threads "1,$full" | tail -1 >&2
"$bin/tier0n-cpux" time "$data/W-math.pdl" --every 2 --scales 1,2 --threads "1,$full" --repeat 5 --arms c0,cov,full |
  python3 -c '
import json, sys
host, commit, token = sys.argv[1:4]
for l in sys.stdin:
    j = json.loads(l)
    j.update(host=host, commit=commit, uptime_token=token, untimed=False)
    print(json.dumps(j), flush=True)
' "$host" "$commit" "$token" | tee -a "$out"
uptime >&2
