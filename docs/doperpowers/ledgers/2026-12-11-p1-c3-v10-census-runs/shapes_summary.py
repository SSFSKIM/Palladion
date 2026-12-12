"""Part 1's admitted play shapes against the reference set (V10 for C3, 2026-12-12), over playlist-shapes.py's record.
python3 -I shapes_summary.py SHAPES.jsonl DIFF.json"""
import json, sys, collections as C
LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
EPS = 1e-9
PLAIN = {"AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"}
plays, rows, errs, units = set(), {}, 0, C.Counter()
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene" and key(d) not in LEFT:
        for e in d.get("events") or []:
            if e[0] == "play":
                plays.add(key(d) + (e[1],))
    elif d["t"] == "shape" and key(d) not in LEFT:
        rows[key(d) + (d["play"],)] = d
    elif d["t"] == "shapes_error" and key(d) not in LEFT:
        errs += 1
    elif d["t"] == "unit":
        units[d["code"]] += 1
rows = {k: v for k, v in rows.items() if k in plays}


def groups(n, out, parent=None):
    if "m" in n:
        out.append((n, parent))
        for c in n["m"]:
            groups(c, out, n)
    return out


def leaves(n, out, lagged=False):
    if "m" in n:
        lag = n["k"] == "Succession" or n["lag"] > 0
        for c in n["m"]:
            if "m" not in c:
                out.append((c, lagged or lag))
            else:
                leaves(c, out, lagged or lag)
    else:
        out.append((n, lagged))
    return out


REM = {"FadeOut", "Uncreate", "RemoveTextLetterByLetter", "UntypeWithCursor", "ShowPassingFlash",
       "ShowPassingFlashWithThinningStrokeWidth", "Broadcast"}
E_last, E_not, E_grp = C.defaultdict(set), C.defaultdict(set), set()
A, B, B2, Ccomp, CS, D1, D2, IN = set(), C.defaultdict(set), set(), C.defaultdict(set), set(), set(), set(), set()
edges = C.defaultdict(set)
for k, d in rows.items():
    gs = [g for t in d["top"] for g in groups(t, [])]
    if d["old"] or d["x"]:
        IN.add(k)
    nested = [(g, p) for g, p in gs if p is not None]
    if nested:
        A.add(k)
        for g, p in nested:
            edges[(p["k"] + ("" if p["c"] in PLAIN else f" ({p['c']})"), g["k"] + ("" if g["c"] in PLAIN else f" ({g['c']})"))].add(k)
    elif gs and len(d["top"]) >= 2:
        for g, _ in gs:
            B[g["k"] + ("" if g["c"] in PLAIN else f" ({g['c']})")].add(k)
        if len(gs) >= 2:
            B2.add(k)
    if gs and all(g["c"] not in PLAIN for g, _ in gs):
        for g, _ in gs:
            Ccomp[g["c"]].add(k)
    for g, _ in gs:
        if g["k"] != "Succession":
            continue
        rem = [("m" not in m and m["c"] in REM) or ("m" in m and m["c"] in REM) for m in g["m"]]
        if any(rem):
            (E_last if rem[-1] and not any(rem[:-1]) else E_not)[g["c"]].add(k)
        if any("m" in m and m["c"] not in REM and any(x["c"] in REM for x, _ in leaves(m, [])) for m in g["m"]):
            E_grp.add(k)
    ls = [x for t in d["top"] for x in leaves(t, [])]
    if any(x["c"] == "ChangeSpeed" for x, _ in ls):
        CS.add(k)
    dur = d["duration"]
    short = {x["i"] for x, _ in ls if x["e"] < dur - EPS}
    if any(lg and x["e"] < dur - EPS for x, lg in ls):
        D1.add(k)
    pairs = {tuple(p) for p in d["old"]} | {tuple(p) for p in d["x"]}
    if any(i in short or j in short for i, j in pairs):
        D2.add(k)
P = print
P("# Part 1's admitted play shapes (frame_clock=\"manim\") against the reference set: a RUN read by structure (each play's tree as")
P("# the release builds it, recorded by playlist-shapes.py's WRITERS=4 rider), not a shape match over an older record.")
P("# Group kinds by the release's class hierarchy: Succession, LaggedStart (LaggedStartMap included), else AnimationGroup; a")
P("# library composite (Flash, ShowPassingFlashWithThinningStrokeWidth, Circumscribe, Blink, Broadcast, TransformMatching*, ...)")
P("# counts as its kind and is named by class beside it. 'Inside the 232' = the play has a mobject-family or extended-footprint")
P("# writer pair (the extended-writers runs' reading), computed per play from this record.")
nin = sum(1 for d in rows.values() if d["old"]), sum(1 for d in rows.values() if d["x"] and not d["old"])
P(f"population: 1,021 files, units {dict(units)}; {fv(plays)} (every play begun, in scenes with a play, a scene that")
P(f"  raised later included, as the writers record counts them; play-count scenes excluded); check: plays with a mobject-family pair {nin[0]}, with an extended pair only {nin[1]} (the 227 and the 5)")
P(f"  plays with a group or two or more leaves (recorded): {len(rows)}; shapes_error lines {errs}; plays whose tree the record cannot tell: {errs}")
inside = lambda s: f"inside the 232: {len(s & IN)}"
P("")
P(f"(a) outside the list, a group with a group member at any depth: {fv(A)}; {inside(A)}")
P("    by outer > inner kind (a play under each edge it has):")
for (o, i), ks in sorted(edges.items(), key=lambda x: -len(x[1])):
    P(f"      {o} > {i}: {fv(ks)}; {inside(ks)}")
P(f"(b) a row 4 or 5 group (no group inside it; a library composite as its kind, named) beside other items in a parallel: {fv(set().union(*B.values()) if B else set())}; "
  f"{inside(set().union(*B.values()) if B else set())}")
for kd, ks in sorted(B.items(), key=lambda x: -len(x[1])):
    P(f"      {kd}: {fv(ks)}; {inside(ks)}")
P(f"    of which two or more groups side by side in the parallel: {fv(B2)}; {inside(B2)}")
allc = set().union(*Ccomp.values()) if Ccomp else set()
P(f"(c) plays whose only groups are library composites (none of Blink, Broadcast or ShowPassingFlashWithThinningStrokeWidth occurs): {fv(allc)}; {inside(allc)}; by class (a play under each class it has):")
for c_, ks in sorted(Ccomp.items(), key=lambda x: -len(x[1])):
    P(f"      {c_}: {fv(ks)}; {inside(ks)}")
P(f"(d1) a leaf inside a lagged group (a Succession, or lag ratio above 0, at any depth) that ends before its play: {fv(D1)}; {inside(D1)}")
P(f"(d2) a leaf that ends before its play and is in a writer pair with another leaf of it: {fv(D2)}; {inside(D2)}")
el, en = set().union(*E_last.values()) if E_last else set(), set().union(*E_not.values()) if E_not else set()
P(f"(e) a Succession (library ones included) with a member that removes its object; removers by the release's class default")
P(f"    (remover=True unless passed otherwise): {', '.join(sorted(REM))}. Unwrite is not one in the release (it leaves its object, emptied);")
P(f"    a remover=True passed by a script to another class is not seen (the record holds classes, not the flag).")
P(f"    some remover is not the last member (in any Succession of the play): {fv(en)}; already under (a): {len(en & A)}; {inside(en)}")
for c_, ks in sorted(E_not.items(), key=lambda x: -len(x[1])):
    P(f"      {c_}: {fv(ks)}")
P(f"    the remover is the last member only (and no Succession of the play has another): {fv(el - en)}; already under (a): {len((el - en) & A)}; {inside(el - en)}")
for c_, ks in sorted(E_last.items(), key=lambda x: -len(x[1])):
    P(f"      {c_}: {fv(ks - en)}")
P(f"    besides: a Succession member that is a group holding a remover leaf (its kind is (a)'s): {fv(E_grp)}; under (a): {len(E_grp & A)}")
P(f"ChangeSpeed anywhere in the play (not on the list; refused by name): {fv(CS)}; {inside(CS)}")
P(f"union of (a) to (e): {fv(A | set().union(*B.values()) | allc | D1 | D2 | el | en)}; {inside(A | set().union(*B.values()) | allc | D1 | D2 | el | en)}")
