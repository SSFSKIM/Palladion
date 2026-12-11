#!/usr/bin/env bash
# The per-core rows' timed batch on one host (percore.py; notes/harness.md, "Per-core rows"): one tools/measure call,
# from the checkout's root, with build/release/bin/pgl-frames built at this commit (percore_untimed.sh builds it and
# proves every row's frames equal production's first).
#   L4:   tools/on l4 --no-sync 'spikes/gpulayer/frame/percore_timed.sh ~/.local/share/tier0n/data <out dir>'
#   mini: tools/gate hold mac --timed --timeout 20 -- 'spikes/gpulayer/frame/percore_timed.sh ~/.local/share/tier0n/data <out dir>'
# Refuses to start (exit 75) unless the one-minute load falls to 3 or below within 300 s of taking the lock. Rows the
# untimed pass's identity log failed are skipped (recorded as skipped). Every row
# records the load at its start and end and the uptime token (Linux: the kernel's boot id; macOS: kern.boottime); on
# Linux the GPU's compute processes are recorded before and after the batch, inside the lock (as l4_wrap.sh does).
# Further arguments go to percore.py (--inputs, --builders, --dry).
set -euo pipefail
data="${1:?usage: percore_timed.sh <data dir> <out dir> [percore.py options]}"
out="${2:?usage: percore_timed.sh <data dir> <out dir> [percore.py options]}"
if [[ "${PERCORE_INNER:-}" != 1 ]]; then
  PERCORE_INNER=1 exec tools/measure "$0" "$@"
fi
shift 2
bin=build/release/bin/pgl-frames
[[ -x "$bin" ]] || { echo "percore_timed.sh: no $bin (run percore_untimed.sh first)" >&2; exit 2; }
for w in W-illus-flat S-60k; do
  [[ -f "$data/$w.pdl" ]] || { echo "percore_timed.sh: no $w.pdl in the data directory" >&2; exit 2; }
done
if [[ "$(uname -s)" == Darwin ]]; then
  load1() { sysctl -n vm.loadavg | awk '{print $2}'; }
  token=$(sysctl -n kern.boottime | sed 's/[^0-9]*\([0-9]*\).*/\1/')
else
  load1() { cut -d' ' -f1 /proc/loadavg; }
  token=$(cat /proc/sys/kernel/random/boot_id)
fi
# Up to 300 s: the untimed pass just before leaves the one-minute load near the core count (28 on the L4), and it
# decays by e every minute.
# Linux: also no other process on the GPU (nvidia-smi's compute processes empty) before the rows start.
gpuapps() { command -v nvidia-smi >/dev/null && nvidia-smi --query-compute-apps=pid,name --format=csv,noheader | tr '\n' ';' || true; }
for i in $(seq 31); do
  l=$(load1); a=$(gpuapps)
  awk -v l="$l" 'BEGIN{exit !(l <= 3)}' && [[ -z "$a" ]] && break
  [[ $i == 31 ]] && { echo "percore_timed.sh: after 300 s the one-minute load is $l and the GPU's other processes are '$a'; not starting" >&2; exit 75; }
  sleep 10
done
skip=build/pgl-scratch/percore/identity.jsonl
[[ -f "$skip" ]] || { echo "percore_timed.sh: no $skip (run percore_untimed.sh first)" >&2; exit 2; }
export PGL_UPTIME_TOKEN="$token"
mkdir -p "$out"
host() {  # host <when>: one JSON line with the load, the token and (Linux) the GPU's compute processes
  local apps=null
  if command -v nvidia-smi >/dev/null; then
    apps="\"$(nvidia-smi --query-compute-apps=pid,name --format=csv,noheader | tr '\n' ';' | tr -d '"')\""
  fi
  echo "{\"section\": \"percore-host\", \"when\": \"$1\", \"at\": \"$(date -u +%H:%M:%SZ)\", \"load_1m\": $(load1), \"uptime_token\": \"$token\", \"gpu_compute_apps\": $apps}" >> "$out/rows.jsonl"
}
host start
echo "percore_timed.sh: starting at load $(load1)" >&2
t0=$(date +%s)
rc=0
python3 spikes/gpulayer/frame/percore.py timed --bin "$bin" --data "$data" --out "$out" --skip-failed "$skip" "$@" || rc=$?
host end
echo "percore_timed.sh: done in $(( $(date +%s) - t0 )) s, rc $rc, $(grep -c . "$out/rows.jsonl") lines in $out/rows.jsonl" >&2
exit $rc
