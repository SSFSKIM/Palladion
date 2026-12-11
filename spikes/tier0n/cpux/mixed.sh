#!/usr/bin/env bash
# CPUX's mixed row (untimed unless the caller holds a timed slot): tier0n-mixed on W-illus-flat and S-60k at 1080p and
# 4K, modes gpu (G2 in full on every frame), cpu (every frame by the executor's workers, composited by G2's
# composite-only entry) and mixed (each next frame to whichever side is free); every frame of a check pass read back
# and compared with G2's model, then a pass that reads nothing back for the rate. From the checkout root:
#   mixed.sh <data dir> <out.jsonl> <commit> <backend: vulkan|metal> <host alias> [workers x threads ...]
# Worker layouts default to "1x0" (one executor with every core) and "4x0" (four sharing them); LOOPS (W-illus-flat,
# default 20) and LOOPS_S (S-60k, 40) set the rate pass's length in loops of the frame list, SLOTS G2's frames in flight,
# MAPPED=1 the executor writing its records in place into G2's staging (map_records, upload_mapped), COMPOSE the
# composite-only entry's form for the CPU frames (plain, lanes, tg, split; default plain). Every line carries
# the host, the commit, the boot id and the one-minute load.
set -euo pipefail
data="${1:?usage: mixed.sh <data dir> <out.jsonl> <commit> <backend> <host> [WxT ...]}"
out="${2:?}"
commit="${3:?}"
backend="${4:?}"
host="${5:?}"
shift 5
layouts=("$@")
[[ ${#layouts[@]} -gt 0 ]] || layouts=("1x0" "4x0")
bin=build/release/bin/tier0n-mixed
[[ -x "$bin" ]] || { echo "mixed.sh: missing $bin" >&2; exit 2; }
token=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || sysctl -n kern.bootsessionuuid)
uptime >&2
for w in W-illus-flat S-60k; do
  case "$w" in W-illus-flat) frames="--every 4" ;; *) frames="--every 1" ;; esac
  for l in "${layouts[@]}"; do
    case "$w" in W-illus-flat) loops="${LOOPS:-20}" ;; *) loops="${LOOPS_S:-40}" ;; esac
    "$bin" "$data/$w.pdl" --backend "$backend" $frames --scales 1,2 --loops "$loops" --modes gpu,cpu,mixed \
      --workers "${l%x*}" --worker-threads "${l#*x}" --slots "${SLOTS:-3}" --mapped "${MAPPED:-0}" --compose "${COMPOSE:-plain}" --check 1 |
      python3 -c '
import json, sys
host, commit, token = sys.argv[1:4]
for l in sys.stdin:
    j = json.loads(l)
    j.update(host=host, commit=commit, uptime_token=token)
    print(json.dumps(j), flush=True)
' "$host" "$commit" "$token" | tee -a "$out" || echo "mixed.sh: $w $l failed" >&2
  done
done
uptime >&2
