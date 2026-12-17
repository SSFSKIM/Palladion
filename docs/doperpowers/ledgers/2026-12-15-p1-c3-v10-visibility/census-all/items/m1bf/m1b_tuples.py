"""Each served-entry leaf's play tuple, by route (M1 for V10, V5 and V13, C3, 2026-12-17): from the own-fps M1b leaf run
(m1b_hooks.py's `tuple`), every leaf whose class is one of the served list's (Add, FadeIn, FadeOut, `.animate`'s
_MethodAnimation, by exact class), with its scene's route (own fps, exact clock) and list group (589 / 605 / rest), so
an exact tuple match against records derived from the goldens runs offline. Also a table of the distinct tuples' play
class and subject tree per route.

    python3 -I m1b_tuples.py m1bf.jsonl routes-own-fps.jsonl census-verdicts.jsonl s605 s589 OUT.jsonl OUT.md"""
import collections as C
import json
import sys

RUN, ROUTES, VERD, L605, L589, OUTJ, OUTM = sys.argv[1:8]
files = {json.loads(x)["kept"]: json.loads(x)["files"] for x in open(VERD)}
route = {json.loads(x)["scene"]: json.loads(x)["route"] for x in open(ROUTES)}
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}
ENTRY = {"Add", "FadeIn", "FadeOut", "_MethodAnimation"}
rows, buf = [], []
for line in open(RUN):
    try:
        d = json.loads(line)
    except ValueError:
        buf = []
        continue
    if d.get("t") != "unit":
        buf.append(d)
        continue
    k = "|".join((d["video"], d["unit"], d["only"][0]))
    for m in (x for x in buf if x.get("t") == "m1b"):
        for p in m["plays"]:
            for lf in p["leaves"]:
                t = lf.get("tuple")
                if t and t["play_class"] in ENTRY:
                    rows.append({"scene": k, "route": route.get(k), "group": "589" if k in s589 else "605" if k in s605
                                 else "rest", "play": p["play"], "path": lf["path"], "line": p.get("line"),
                                 "play_kwargs": p.get("play_kwargs"), "tuple": t})
    buf = []
with open(OUTJ, "w") as f:
    for r in rows:
        f.write(json.dumps(r, sort_keys=True) + "\n")
tab = C.defaultdict(lambda: C.defaultdict(set))
for r in rows:
    tab[r["route"]][(r["tuple"]["play_class"], json.dumps(r["tuple"]["subject"])[:120])].add(r["scene"])
L = ["# Served-entry play tuples by route (own fps; exact-clock route)", "",
     f"{len(rows)} leaves of Add, FadeIn, FadeOut and _MethodAnimation in {len({r['scene'] for r in rows})} scenes; "
     "every tuple is in tuples.jsonl. Per route: play class and subject tree, distinct scenes [files].", ""]
for rt in sorted(tab, key=str):
    L += [f"## Route {rt or 'None (no updater route)'}", "", "| play class | subject | scenes [files] |", "|---|---|---|"]
    for (pc, sj), s in sorted(tab[rt].items(), key=lambda x: -len(x[1]))[:60 if rt is None else 10000]:
        L.append(f"| {pc} | `{sj}` | {len(s)} [{sum(files[x] for x in s)}] |")
    L.append("")
open(OUTM, "w").write("\n".join(L) + "\n")
print("\n".join(L[:6]))
