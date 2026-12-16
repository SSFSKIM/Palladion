"""rawpair.py CASE RELEASE.json CASES.jsonl NAME: the release's box of NAME and the evaluated package's at the same
frame index, every frame (no segment alignment), with the frame counts of both."""
import json, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
_a = sys.argv[1:]; sys.argv = sys.argv[:1]
import admit, populations  # noqa: E402
o = populations._oracle(); adapter = o["adapter"]
case = {json.loads(l)["id"]: json.loads(l) for l in open(_a[2]) if l.strip()}[_a[0]]
rel = json.loads(Path(_a[1]).read_text())
s, wire = admit._build_admitted(lambda: adapter.spell(case)[0], [], {}, "x", {})
ev = admit._GeoEv(wire, Path(tempfile.mkdtemp()))
nm = _a[3]
print(_a[0], "release frames", rel["frames"], "evaluated", len(ev.frames))
for k in range(max(rel["frames"], len(ev.frames))):
    r = rel["geo"][k].get(nm) if k < len(rel["geo"]) else None
    b = ev.box([nm], k) if k < len(ev.frames) else None
    d = max(abs(x - y) for x, y in zip(r, b)) * admit.PX if r and b else None
    print(k, "rel", [round(x, 4) for x in r] if r else None, "sdk", [round(x, 4) for x in b] if b else None,
          f"{d:.2f}px" if d is not None else "")
