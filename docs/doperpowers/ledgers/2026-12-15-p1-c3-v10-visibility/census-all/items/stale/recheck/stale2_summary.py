"""The stale re-check's summary (M1 for V10 and V11, C3, 2026-12-17): the scenes behind the stale run's probed plays
rerun under admit-stale2.py (census + stale_hooks.py + stale2_hooks.py), a run of the mirror. Per subject row: the
entry probe (stale_hooks, as in the stale run), the writer kind of each updater, the drawn state against fresh after the
first update_to_time, at the last in-play frame and at the frame after, and both predicates side by side:
  old:       an off-list subject whose own updaters at dt 0 move it more than 1 px at the play's entry;
  corrected: an off-list subject whose drawn state at the last in-play frame differs from fresh by more than 1 px.

    python3 stale2_summary.py stale2.jsonl OUT.md"""
import json
import sys

RUN, OUT = sys.argv[1:3]
units, buf = [], []
for line in open(RUN):
    try:
        d = json.loads(line)
    except ValueError:
        buf = []
        continue
    if d.get("t") != "unit":
        buf.append(d)
        continue
    units.append(("|".join((d["video"], d["unit"], d["only"][0])), d, buf))
    buf = []


def px(r):
    if not r:
        return "-"
    if r.get("error"):
        return r["error"]
    if r.get("dist") == float("inf"):
        return "inf"
    return f"{r['dist']:.4g} u ({r['px']:.3g} px)" + (", paint differs" if r.get("paint_differs") else "")


L = ["# The stale re-check (a run of the mirror)", "",
     "| scene | play | line | animation on subject | list | entry (old) | writers | drawn: first frame | last frame "
     "| frame after | old | corrected |", "|---|---|---|---|---|---|---|---|---|---|---|---|"]
old_n = new_n = 0
old_s, new_s = set(), set()
errs = []
for k, ud, lines in units:
    st = [x for x in lines if x.get("t") == "stale"]
    s2 = [x for x in lines if x.get("t") == "stale2"]
    if not st or not s2:
        errs.append(f"`{k}`: no record (exit {ud.get('code')}, late {ud.get('late')})")
        continue
    if s2[0]["errors"] or st[0]["errors"]:
        errs.append(f"`{k}`: hook errors {st[0]['errors']} {s2[0]['errors']}")
    rows1 = st[0]["rows"]
    for i, r in enumerate(s2[0]["rows"]):
        e = rows1[i] if i < len(rows1) else {}
        old = e.get("status") == "stale" and r["on_list"] != "on"
        new = bool(r.get("stale_corrected"))
        old_n += old
        new_n += new
        if old:
            old_s.add(k)
        if new:
            new_s.add(k)
        w = ", ".join(f"{x.get('kind')} ({x.get('first_param')}; free {', '.join(x.get('free') or []) or '-'})"
                      for x in r.get("writers") or [])
        ent = (f"{e.get('status')}, {e['dist']:.4g} u ({e['dist_px']:.3g} px)" if e.get("dist_px") is not None
               else e.get("status", "-"))
        L.append(f"| `{k}` | {r['play']} | {r['line']} | {r['anim']} on {r['subject']} | {r['on_list']} | {ent} | {w} | "
                 f"{px(r.get('drawn_first'))} | {px(r.get('drawn_last'))} | {px(r.get('drawn_after'))} | "
                 f"{'stale' if old else '-'} | {'stale' if new else '-'}{' (first frame)' if r.get('judged_at') == 'first' else ''} |")
L += ["", f"Old predicate: {old_n} rows in {len(old_s)} scene files; corrected: {new_n} rows in {len(new_s)} scene files.",
      "Each row of the corrected column is judged at the last in-play frame (marked where only the first frame was "
      "recorded); the first frame also carries the animation's own in-flight change, so it is reported, not judged."]
if errs:
    L += [""] + errs
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
