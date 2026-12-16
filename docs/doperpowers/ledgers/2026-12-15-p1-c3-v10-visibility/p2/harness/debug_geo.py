"""debug_geo.py CASE RELEASE.json: per frame, the release's and the SDK's box of each named object (first frames)."""
import json, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
_a = sys.argv[1:]; sys.argv = sys.argv[:1]
import admit, populations, common  # noqa: E402
o = populations._oracle(); adapter, grammar = o["adapter"], o["grammar"]
case = grammar.sample(int(_a[0][3:]))
rel = json.loads(Path(_a[1]).read_text())
s, wire = admit._build_admitted(lambda: adapter.spell(case)[0], [], {}, "x", {})
tmp = Path(tempfile.mkdtemp())
ev = admit._GeoEv(wire, tmp)
print("case", json.dumps(case)[:600])
print("frames rel", rel["frames"], "sdk", len(ev.frames), "keys", list(ev.ids)[:12])
for k in range(min(8, len(rel["geo"]))):
    for nm, box in rel["geo"][k].items():
        row = [f"{v:+.4f}" for v in box]
        sd = {d: ev.box([nm], k + d) for d in (-1, 0, 1) if 0 <= k + d < len(ev.frames)}
        print(k, nm, row, {d: [f"{v:+.4f}" for v in b] if b else None for d, b in sd.items()})
