"""matrix.py O: per head, each oracle control's verdict (P2's case_verdict) with max px and frames over 1 px, and each
hand case's first detail line; writes O/matrix.json and prints a table."""
import json, sys, re
from pathlib import Path
O = Path(sys.argv[1])
sys.path.insert(0, str(O / "harness"))
from summarize import case_verdict  # noqa: E402
HEADS = ["main", "v5-silent-c", "v5-m1b", "v5-morph-after-write", "v5-remove-head", "v11-silent", "v11-forms", "v11-errors",
         "v11-diagnostics", "v11-3d", "v12-transform", "v12-transform-gate", "v3-release-spans", "v3-scenelist-seam"]
out = {}
for h in HEADS:
    rows = {}
    for l in (O / "out" / f"{h}.jsonl").read_text().splitlines():
        r = json.loads(l)
        v, why = case_verdict(r)
        m = r.get("measure") or {}
        st = r.get("stands")
        rows[r["case"]] = {"verdict": v, "why": why, "max_px": m.get("max_px"), "over": m.get("frames_over_1px"),
                           "frames": m.get("frames"), "pres": m.get("presence_frames_differ"),
                           "order": m.get("order_frames_differ"),
                           "stands": st if isinstance(st, (str, type(None))) else
                           {k: st.get(k) for k in ("family", "type", "code", "qualname", "file", "line", "msg")}}
    for f in sorted((O / "work" / f"detail-{h}").glob("h*.txt")):
        t = f.read_text().splitlines()
        rows[f.stem] = {"detail": t[0] if t else "", "lines": len(t),
                        "px": max([float(x) for x in re.findall(r"BOX \S+ ([\d.]+)px", "\n".join(t))] or [0.0]),
                        "pres": any("PRES" in x for x in t), "order": any("ORDER" in x for x in t)}
    out[h] = rows
(O / "matrix.json").write_text(json.dumps(out, indent=1))
cases = list(out["main"])
for c in cases:
    cells = []
    base = None
    for h in HEADS:
        r = out[h].get(c, {})
        if "verdict" in r:
            s = r["verdict"][:3] + ("" if r["verdict"] != "visibly different" else f" {r['max_px']:.1f}/{r['over']}/p{r['pres']}/o{r['order']}") \
                if r["verdict"] != "not admitted" else "REF " + str((r["stands"] or {}).get("family") if isinstance(r["stands"], dict) else r["stands"])
            if r["verdict"] == "within tolerance" and r.get("frames") and r["frames"][0] != r["frames"][1]:
                s += f" fc{r['frames']}"
        else:
            d = r.get("detail", "")
            s = ("REF " + d.split(" ", 4)[3][:60]) if " REFUSED" in d or " ERROR" in d else \
                (d.split(" row ")[1].split(" ")[0] if " row " in d else d[:40]) + f" {r.get('px', 0):.1f}" + (" P" if r.get("pres") else "") + (" O" if r.get("order") else "")
        cells.append(s)
    same = all(x == cells[0] for x in cells)
    print(c, "| ALL HEADS:" if same else "|", cells[0] if same else " || ".join(f"{h}={x}" for h, x in zip(HEADS, cells) if x != cells[0] or h == "main"))
