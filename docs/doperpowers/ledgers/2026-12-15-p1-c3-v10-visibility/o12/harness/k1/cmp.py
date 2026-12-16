"""cmp.py A.jsonl B.jsonl [...]: per case, the admit readings side by side (clock, admitted/stands, max px, frames over
1 px, presence / order frames, frames release/sdk), with P2's case verdict."""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "harness"))
from summarize import case_verdict  # noqa: E402


def load(p):
    out = {}
    txt = Path(p).read_text()
    rows = json.loads(txt) if p.endswith(".json") else [json.loads(l) for l in txt.splitlines() if l.strip()]
    for r in rows:
        out[(r["pop"], r["case"], r["family"])] = r
    return out


def cell(r):
    if r is None:
        return "-"
    v, why = case_verdict(r)
    m = r.get("measure") or {}
    if not r.get("admitted"):
        st = r.get("stands")
        return f"[{r.get('clock')}] not admitted: {st if isinstance(st, str) else st.get('family')}"
    mp = m.get("max_px")
    return (f"[{r.get('clock')}] {v}: px {'' if mp is None else round(mp, 2)} >1px {m.get('frames_over_1px')} "
            f"pres {m.get('presence_frames_differ', m.get('presence_boundaries_differ'))} "
            f"ord {m.get('order_frames_differ', m.get('order_boundaries_differ'))} fr {m.get('frames')} "
            f"style {m.get('style_max_stroke_width_diff') or m.get('style_max_diff') or ''}")


files = sys.argv[1:]
ds = [load(f) for f in files]
keys = [k for k in ds[0]] + [k for d in ds[1:] for k in d if k not in ds[0]]
seen = set()
for k in keys:
    if k in seen:
        continue
    seen.add(k)
    print(k[1], "|", k[2][:40])
    for f, d in zip(files, ds):
        print("   ", Path(f).name[:28].ljust(28), cell(d.get(k)))
