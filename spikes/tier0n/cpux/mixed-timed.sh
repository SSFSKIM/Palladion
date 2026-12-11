#!/usr/bin/env bash
# CPUX's mixed row, timed: run it under tools/measure inside the caller's hold, from the checkout root on the L4:
#   tools/measure spikes/tier0n/cpux/mixed-timed.sh <data dir> <out.jsonl>
# W-illus-flat (every 4th frame, LOOPS loops, default 60) and S-60k (all 8 frames, LOOPS_S, default 100) at 1080p and
# 4K; G2 in full at 3 slots; 4 workers of 7 threads; records written in place (map_records); the split composite. Per
# workload and scale: the check passes first (every frame of every mode read back against G2's model), the
# calibration (each kind of submission alone), then a rate pass per mode (gpu, cpu, mixed) that reads nothing back.
# Every row carries the host, the binary's commit (CPUX_COMMIT) and sha, the script's sync, the uptime token and the
# foreign-CPU column (foreign_cores, self_cores, ncpu); "untimed" false. CPUX_EXPECT_SHA (a prefix) refuses another
# binary. A workload whose check fails is reported on stderr and the batch goes on.
set -euo pipefail
cd "$(dirname "$0")/../../.."  # the checkout root, whatever the caller's directory
data="${1:?usage: mixed-timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: mixed-timed.sh <data dir> <out.jsonl>}"
bin=${CPUX_MIXED_BIN:-build/release/bin/tier0n-mixed}
[[ -x "$bin" ]] || { echo "mixed-timed: missing $bin" >&2; exit 2; }
sha=$(sha256sum "$bin" | cut -d' ' -f1)
if [[ -n "${CPUX_EXPECT_SHA:-}" && "$sha" != "${CPUX_EXPECT_SHA}"* ]]; then
  echo "mixed-timed: $bin is $sha, not ${CPUX_EXPECT_SHA}" >&2
  exit 2
fi
commit=${CPUX_COMMIT:-unknown}
sync=$(cat .pld-sync-commit 2>/dev/null || echo unknown)
token=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || sysctl -n kern.bootsessionuuid)
host=${CPUX_HOST:-palladion-l4}
start=$(date +%s)
echo "== mixed-timed.sh $(date -u +%H:%M:%SZ) commit $commit bin ${sha:0:16} load $(cut -d' ' -f1-3 /proc/loadavg 2>/dev/null)"
nvidia-smi --query-gpu=name,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader 2>/dev/null || true
for w in W-illus-flat S-60k; do
  case "$w" in W-illus-flat) frames=(--every 4) loops="${LOOPS:-60}" ;; *) frames=(--every 1) loops="${LOOPS_S:-100}" ;; esac
  "$bin" "$data/$w.pdl" --backend vulkan "${frames[@]}" --scales 1,2 --loops "$loops" --modes gpu,cpu,mixed \
    --workers 4 --worker-threads 7 --slots 3 --mapped 1 --compose split --check 1 |
    python3 -c '
import json, sys
host, commit, sha, sync, token = sys.argv[1:6]
for l in sys.stdin:
    if not l.startswith("{"): continue
    j = json.loads(l)
    j.update(host=host, commit=commit, bin_sha=sha[:16], script_sync=sync, uptime_token=token, untimed=False,
             timed="tools/measure")
    print(json.dumps(j), flush=True)
' "$host" "$commit" "$sha" "$sync" "$token" | tee -a "$out" || echo "mixed-timed: $w failed or a check differed" >&2
done
echo "== mixed-timed.sh done $(date -u +%H:%M:%SZ), $(( $(date +%s) - start )) s, $(grep -c '^{' "$out") rows in $out"
