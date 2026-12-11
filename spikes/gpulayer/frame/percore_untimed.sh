#!/usr/bin/env bash
# The per-core rows' untimed checks on one host (percore.py; notes/harness.md, "Per-core rows"), from the checkout's
# root inside tools/env: builds pgl-frames, records the host (cores, memory, GPU), proves every row's frames equal
# production's frame for frame (percore.py identity), then runs every timed row on two frames (the dry run).
#   L4:   tools/on l4 'spikes/gpulayer/frame/percore_untimed.sh ~/.local/share/tier0n/data'
#   mini: tools/gate hold mac --timeout 30 -- 'spikes/gpulayer/frame/percore_untimed.sh ~/.local/share/tier0n/data'
# Output under build/pgl-scratch/percore. Exits 1 if a row's frames differ or a row fails.
set -uo pipefail
data="${1:?usage: percore_untimed.sh <data dir> [percore.py options]}"
shift
# PERCORE_JOBS caps the build's jobs (the mini's build: 4).
cmake --build --preset release --target pgl-frames ${PERCORE_JOBS:+-j $PERCORE_JOBS} ${PALLADION_BUILD_LOAD:+-- -l $PALLADION_BUILD_LOAD} 2>&1 | grep -E "error|FAILED" | head
[[ -x build/release/bin/pgl-frames ]] || { echo "percore_untimed.sh: pgl-frames did not build" >&2; exit 2; }
bin=build/release/bin/pgl-frames
s=build/pgl-scratch/percore
rm -rf "$s"
mkdir -p "$s"
if [[ "$(uname -s)" == Darwin ]]; then
  echo "host: $(sysctl -n hw.ncpu) cores, $(( $(sysctl -n hw.memsize) / 1073741824 )) GB, load $(sysctl -n vm.loadavg)"
else
  echo "host: $(nproc) cores, $(free -g | awk '/^Mem:/{print $2}') GB, load $(cut -d' ' -f1-3 /proc/loadavg)"
  nvidia-smi --query-gpu=name,memory.total --format=csv,noheader || true
fi
rc=0
# The identity log is what percore_timed.sh --skip-failed reads: a row whose frames differ is not timed.
python3 spikes/gpulayer/frame/percore.py identity --bin "$bin" --data "$data" --out "$s/id" "$@" | tee "$s/identity.jsonl"
[[ ${PIPESTATUS[0]} == 0 ]] || rc=1
# Rows whose frame slots or Stream rings did not fit are named plainly (DID NOT FIT lines above); nothing falls back to
# another memory, which would change what the timed row measures.
if grep -q '^DID NOT FIT' "$s/identity.jsonl"; then
  echo "percore_untimed.sh: $(grep -c '^DID NOT FIT' "$s/identity.jsonl") rows did not fit in memory; nothing fell back to another memory"
fi
python3 spikes/gpulayer/frame/percore.py timed --dry --bin "$bin" --data "$data" --out "$s/dry" "$@" 2>/dev/null || rc=1
echo "dry run: $(grep -c '"errors": 0' "$s/dry/rows.jsonl") of $(grep -c . "$s/dry/rows.jsonl") rows clean"
grep -v '"errors": 0' "$s/dry/rows.jsonl" | cut -c1-300
exit $rc
