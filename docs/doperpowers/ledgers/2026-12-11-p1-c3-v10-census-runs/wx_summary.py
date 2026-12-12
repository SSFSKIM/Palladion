"""C3's extended-writers count (2026-12-12) over playlist-wx.py's `wx` lines (WRITERS=2), beside the writers record.
python3 -I wx_summary.py WX.jsonl WRITERS.jsonl DIFF.json PICK.json"""
import json, sys, collections as C
LEFT = {tuple(k) for k in json.load(open(sys.argv[3]))}
PICKED = {tuple(x[:2]) for x in json.load(open(sys.argv[4]))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
P = print
rows, errs, scenes, units = {}, 0, set(), C.Counter()
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "wx" and key(d) not in LEFT:
        rows[key(d) + (d["play"],)] = d
    elif d["t"] == "wx_error":
        errs += 1
    elif d["t"] == "scene" and key(d) not in LEFT and not d.get("error"):
        scenes.add(key(d))
    elif d["t"] == "unit":
        units[d.get("rc", d.get("exit", d.get("code")))] += 1
old227 = set()
for l in open(sys.argv[2]):
    d = json.loads(l)
    if d["t"] == "writers" and key(d) not in LEFT:
        old227.add(key(d) + (d["play"],))
RIDER = sys.argv[5] if len(sys.argv) > 5 else "WRITERS=2 rider (playlist-wx.py, a copy of playlist.py)"
P(f"A run (not a shape match): the ordered pass's instrument with the {RIDER}, "
  "the same driver, sandbox and release (manim 0.20.1), palladion-cpu, 16 wide.")
P(f"population: {len(PICKED)} of the 1,021 files rerun; unit lines {sum(units.values())} {dict(units)}; "
  f"{len(scenes)} scenes that ran without raising (play-count scenes excluded as in writers_summary.py); wx_error lines {errs}")
oldk = {k for k, d in rows.items() if d["old"]}
newk = {k for k, d in rows.items() if d["x"] and not d["old"]}
P(f"check: plays with a mobject-family pair here {fv(oldk)}; the writers record's, in these files: "
  f"{fv({k for k in old227 if k[:2] in PICKED})}; here and not there {len(oldk - old227)}, there and not here "
  f"{len({k for k in old227 if k[:2] in PICKED} - oldk)}")
P(f"plays with an extended pair and no old pair (two leaves of one play, not of one TransformMatching group, whose "
  f"footprints widened by the _RECEIVERS table's second object share a node, where no two leaves' release mobject "
  f"families do; so outside the 227): {fv(newk)}")
def tmt(d, i):
    return any(w == "tm:TransformMatchingTex" for w in d["leaves"][i]["why"])
tk = {k for k in newk if all(tmt(rows[k], i) or tmt(rows[k], j) for i, j, _ in rows[k]["x"])}
anyt = {k for k in newk if any(tmt(rows[k], i) or tmt(rows[k], j) for i, j, _ in rows[k]["x"])}
P(f"  of which every extended pair has a TransformMatchingTex side: {fv(tk)}; some pair has one: {fv(anyt)}; "
  f"without TransformMatchingTex: {fv(newk - tk)}")
side = lambda d, i: (d["leaves"][i]["why"][-1].split(":")[-1] if d["leaves"][i]["why"] and d["leaves"][i]["why"][-1].startswith("tm:")
                     else d["leaves"][i]["cls"])
pc = C.defaultdict(set)
for k in newk:
    d = rows[k]
    for i, j, _ in d["x"]:
        pc[tuple(sorted((side(d, i), side(d, j))))].add(k)
P("  by class pair (a TransformMatching piece named by its group; a play under each pair it has):")
for p, ks in sorted(pc.items(), key=lambda x: -len(x[1])):
    P(f"    {p[0]} + {p[1]}: {fv(ks)}")
if any("rw" in d for d in rows.values()):
    rwk = {k for k, d in rows.items() if d.get("rw") and not d["old"] and not d["x"]}
    P(f"plays with a read/write pair and no old or extended writer pair (a leaf's read object, as the _RECEIVERS table "
      f"at f47781a19 lists reads, shares a node with another leaf's widened footprint, the two not of one "
      f"TransformMatching group; reader beside reader not counted): {fv(rwk)}")
    isb = lambda r: r.startswith("builder:")
    P(f"  of which some pair is a non-builder read: {fv({k for k in rwk if any(not isb(p[3]) for p in rows[k]['rw'])})}")
    P(f"  of which some pair is a builder's next_to argument: {fv({k for k in rwk if any(p[3] == 'builder:next_to' for p in rows[k]['rw'])})}")
    P(f"  counted if builder reads were next_to only: "
      f"{fv({k for k in rwk if any(not isb(p[3]) or p[3] == 'builder:next_to' for p in rows[k]['rw'])})}")
    rc = C.defaultdict(set)
    for k in rwk:
        for p in rows[k]["rw"]:
            rc[p[3]].add(k)
    P("  by read role (a play under each role it has):")
    for r, ks in sorted(rc.items(), key=lambda x: -len(x[1])):
        P(f"    {r}: {fv(ks)}")
