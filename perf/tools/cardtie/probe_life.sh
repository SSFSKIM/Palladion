#!/usr/bin/env bash
# K6.g: the probe build's renders of a frame range with its records, summarised per frame by
# probe_read.py (inversions; the rebuilt front layer checked against the entity buffer). The probe
# writes one file per frame with 3D content, in order, so FIRST must be the first frame with any
# (frames without it write none); SKIP_RENDER=1 summarises an earlier run's files again.
#   perf/tools/cardtie/probe_life.sh PACKAGE FIRST LAST OUTDIR   (from the probe checkout, inside tools/env)
set -euo pipefail
pkg="$1"; first="$2"; last="$3"; out="$4"
mkdir -p "$out"  # the probe opens its files before the render makes any directory
if [ -z "${SKIP_RENDER:-}" ]; then
  rt=$(mktemp -d /tmp/cardtie-rt-XXXXXX)  # mktemp makes it 0700; short, for the daemon's socket path
  trap 'PALLADION_RUNTIME_DIR="$rt" build/release/bin/palladion daemon stop >/dev/null 2>&1 || true; rm -rf "$rt"' EXIT
  export PALLADION_RUNTIME_DIR="$rt" PLD_PROBE_OUT="$out/p"
  build/release/bin/palladion render "$pkg" --preset preview --size 640x360 --frames "$first-$last" --entity --no-cache --no-reuse --out "$out/r" >/dev/null
  unset PLD_PROBE_OUT
fi
n=$((last - first + 1))
for ((i = 0; i < n; i++)); do
  f=$((first + i))
  python3 perf/tools/cardtie/probe_read.py "$out/p.$i.bin" --entity "$out/r/frames/$(printf %06d "$f").entity" --json "$out/s.$f.json" > /dev/null
done
python3 - "$out" "$first" "$last" <<'PY'
import json, sys
out, a, b = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rows = []
for f in range(a, b + 1):
    d = json.load(open(f"{out}/s.{f}.json"))
    ok = all(len(v) == 1 for v in (d["entity"] or {}).values())
    rows.append({"frame": f, "inverted": d["inverted_pixels"], "inverted_full": d["inverted_full"], "inked": d["inked"], "entity_consistent": ok})
json.dump(rows, open(f"{out}/life.json", "w"), indent=0)
nz = [r for r in rows if r["inverted"]]
print(f"frames {a}-{b}: {len(nz)} with inversions; inverted pixels min/max {min(r['inverted'] for r in rows)}/{max(r['inverted'] for r in rows)}; "
      f"full-ink inverted max {max(r['inverted_full'] for r in rows)}; rebuilt front matches entity in {sum(r['entity_consistent'] for r in rows)} of {len(rows)}")
PY
rm -f "$out"/r/frames/*.rgba
