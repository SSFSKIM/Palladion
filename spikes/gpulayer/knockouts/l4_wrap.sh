#!/usr/bin/env bash
# Spike B's timed turn on the L4: records the uptime token, the load and any GPU process around a batch (run it under
# tools/measure: `tools/measure spikes/gpulayer/frame/l4_wrap.sh <name> <command...>`).
set -uo pipefail
what="$1"; shift
apps() { nvidia-smi --query-compute-apps=pid,name --format=csv,noheader | tr '\n' ';'; }
echo "[wrap] $what start $(date -u +%H:%M:%SZ) token $(cat /proc/sys/kernel/random/boot_id) load $(cut -d' ' -f1-3 /proc/loadavg)"
echo "[wrap] $what gpu processes before: $(apps)"
"$@"
rc=$?
echo "[wrap] $what gpu processes after: $(apps)"
echo "[wrap] $what end $(date -u +%H:%M:%SZ) load $(cut -d' ' -f1-3 /proc/loadavg) rc $rc"
exit $rc
