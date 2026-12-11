#!/usr/bin/env bash
# spike B's untimed checks on one host (notes/harness.md), from the checkout's root inside tools/env: the timed matrix's
# dry run, then identity.py over W-math (1080p, 4K) and the given packages (1920x1080). Output under build/pgl-scratch.
#   [SCALES=1,2] [SECTIONS=reference,matrix,mutations] [DRY=1] spikes/gpulayer/frame/untimed.sh <max threads> [package.pldn...]
# (identity.py runs no mutation on Metal: notes/harness.md)
set -uo pipefail
threads="${1:?usage: untimed.sh <max threads> [package...]}"
shift
cmake --build --preset release --target pgl-frames pld-tier0-gpu 2>&1 | grep -E "error|FAILED" | head
bin=build/release/bin/pgl-frames
s=build/pgl-scratch
if [ "${DRY:-1}" = 1 ]; then
  rm -rf "$s/dry"
  tools/gate blobs run ci/blobs/k5.json "spikes/gpulayer/frame/timed.sh \$PALLADION_GATE_BLOBS/W-math.pdl $s/dry --dry --rows A,B,C,D,P"
  echo "dry run: $(grep -c '"errors": 0' "$s/dry/rows.jsonl") of $(grep -c . "$s/dry/rows.jsonl") rows clean"
  grep -v '"errors": 0' "$s/dry/rows.jsonl" | cut -c1-300
fi
tools/gate blobs run ci/blobs/k5.json "python3 spikes/gpulayer/frame/identity.py --bin $bin --out $s/id-w --pdl \$PALLADION_GATE_BLOBS/W-math.pdl --scales ${SCALES:-1,2} --sections ${SECTIONS:-reference,matrix,mutations} --max-threads $threads"
pk=()
for p in "$@"; do pk+=(--package "$p"); done
[ ${#pk[@]} -gt 0 ] && python3 spikes/gpulayer/frame/identity.py --bin "$bin" --out "$s/id-p" "${pk[@]}" --size 1920x1080 \
  --sections reference,matrix --matrix extremes --max-threads "$threads"
exit 0
