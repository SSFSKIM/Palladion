#!/usr/bin/env bash
# Spike C: the same frame under two reuse groupings has one key. For each scene, keys per frame with
# resident records (default) and with every step treated as varying (nothing resident) on 3 threads,
# at 1 and 8 shutter steps; prints the number of frames whose prototype keys differ (must be 0).
# From the checkout root inside tools/env: spikes/framevalues/tools/keys_grouping.sh <outdir>
set -u
OUT=${1:-fv-out/grouping}
mkdir -p "$OUT"
B=build/release/spikes/framevalues/pld-fv
P=fv-out/pk
for s in circle_area vertex_form expr_surface foundation_seams morph_algebra camera_grid w_math static_paths glyph_tiling_715_glyph foundation_seams_plot vertex_form_late; do
  x=""
  case $s in glyph_tiling_715_glyph) x="--frames 0:60";; static_paths) x="--frames 0:200";; esac
  for st in 1 8; do
    $B verify $P/$s.pldn --steps $st $x --jsonl "$OUT/$s.s$st.a.jsonl" > /dev/null 2>&1
    $B verify $P/$s.pldn --steps $st $x --all-dynamic --threads 3 --shuffle --jsonl "$OUT/$s.s$st.b.jsonl" > /dev/null 2>&1
    python3 - "$OUT/$s.s$st.a.jsonl" "$OUT/$s.s$st.b.jsonl" "$s" "$st" <<'PY'
import json, sys
def keys(p):
    return {j["frame"]: j["proto"] for j in map(json.loads, open(p))}
a, b = keys(sys.argv[1]), keys(sys.argv[2])
common = sorted(set(a) & set(b))
d = sum(a[f] != b[f] for f in common)
print(f"{sys.argv[3]} steps={sys.argv[4]} frames={len(common)} only_a={len(set(a)-set(b))} only_b={len(set(b)-set(a))} differ={d}")
PY
    rm -f "$OUT/$s.s$st.a.jsonl" "$OUT/$s.s$st.b.jsonl"
  done
done
