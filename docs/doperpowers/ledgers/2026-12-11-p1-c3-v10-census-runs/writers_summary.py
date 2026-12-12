"""C3's writers count (2026-12-12) over the ordered pass's `writers` lines (playlist.py with WRITERS=1).
python3 -I writers_summary.py RECORD.jsonl DIFF.json"""
import json, sys, collections as C
LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
EPS = 1e-9
rows, errs, scenes = [], 0, set()
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "writers" and key(d) not in LEFT:
        rows.append((key(d) + (d["play"],), d))
    elif d["t"] == "writers_error":
        errs += 1
    elif d["t"] == "scene" and key(d) not in LEFT and not d.get("error"):
        scenes.add(key(d))
P = print
lagged = lambda l: any(c[0] == "Succession" or c[0] == "LaggedStart" or (c[0] == "AnimationGroup" and c[1] > 0) for c in l["chain"])
P(f"population: {len(scenes)} scenes that ran without raising (play-count scenes excluded); writers_error lines {errs}")
P(f"plays where two or more leaves share a family member: {fv({k for k, _ in rows})}")
pairs, short, lag, tdiff, gapshape, tsame = C.Counter(), set(), set(), set(), set(), set()
pair_plays = C.defaultdict(set)
for k, d in rows:
    L = d["leaves"]
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        pair_plays[tuple(sorted((a["cls"], b["cls"])))].add(k)
        if a["end"] < d["duration"] - EPS or b["end"] < d["duration"] - EPS:
            short.add(k)
        if lagged(a) or lagged(b):
            lag.add(k)
        if a["transform"] and b["transform"] and isinstance(a.get("props"), list) and isinstance(b.get("props"), list):
            (tdiff if set(a["props"]) != set(b["props"]) else tsame).add(k)
        for x, y in ((a, b), (b, a)):
            if x["end"] < d["duration"] - EPS and x["rate"].get("moves") and y["start"] > x["end"] + EPS:
                gapshape.add(k)
P(f"  with a sharing writer that ends before the play: {fv(short)}")
P(f"  with a sharing writer inside a Succession or a lagged group (LaggedStart, AnimationGroup lag > 0): {fv(lag)}")
P(f"  two Transform-family items sharing a member whose changed properties differ: {fv(tdiff)}; whose are equal: {fv(tsame)}")
P(f"  a sharing writer that ends before the play with a rate that moves past 1, then a sharer starting after a gap: {fv(gapshape)}")
P("by class pair (plays):")
for p, ks in sorted(pair_plays.items(), key=lambda x: -len(x[1]))[:40]:
    P(f"  {p[0]} + {p[1]}: {fv(ks)}")


# ---- C3's two splits (2026-12-12). The record keeps each leaf's chain of enclosing groups by class, lag and rate,
# not group identity, so "in one Succession" is two leaves whose chains are equal and hold a Succession (two
# Successions of one play with equal chains would be read as one).
def place(l):
    cls = [c[0] for c in l["chain"]]
    if not cls:
        return "top-level"
    if "Succession" in cls:
        return "Succession"
    if any(c[0] == "LaggedStart" or (c[0] == "AnimationGroup" and c[1] > 0) for c in l["chain"]):
        return "lagged group"
    return "lag-0 group"


def pair_place(a, b):
    pa, pb = place(a), place(b)
    if pa == pb and (pa == "top-level" or a["chain"] == b["chain"]):
        return {"top-level": "both top-level", "Succession": "in one Succession", "lagged group": "in one lagged group",
                "lag-0 group": "in one lag-0 group"}[pa]
    return "mixed"


same_obj, tdiff_place, hidden = C.defaultdict(set), C.defaultdict(set), C.defaultdict(set)
for k, d in rows:
    L = d["leaves"]
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        if a["cls"] == b["cls"] == "_MethodAnimation" and n == a["fam_n"] == b["fam_n"]:
            same_obj[pair_place(a, b)].add(k)
        if a["transform"] and b["transform"] and isinstance(a.get("props"), list) and isinstance(b.get("props"), list) \
                and set(a["props"]) != set(b["props"]):
            pp = pair_place(a, b)
            tdiff_place[pp].add(k)
            if not set(b["props"]) & set(a["props"]):  # j is listed after i (leaves are in listed, depth-first order)
                hidden[pp].add(k)
P("two or more _MethodAnimation leaves on the identical mobject (equal families), by placement:")
P(f"  any: {fv(set().union(*same_obj.values()) if same_obj else set())}")
for p_, ks in sorted(same_obj.items(), key=lambda x: -len(x[1])):
    P(f"  {p_}: {fv(ks)}")
P("two Transform-family sharers whose changed properties differ, by placement (and: the later-listed changes nothing the earlier changes):")
for p_, ks in sorted(tdiff_place.items(), key=lambda x: -len(x[1])):
    P(f"  {p_}: {fv(ks)}; later-listed disjoint: {fv(hidden.get(p_, set()))}")
P(f"  any later-listed disjoint: {fv(set().union(*hidden.values()) if hidden else set())}")


# ---- V1's third shape (2026-12-12): every pair of _MethodAnimation sharers, split by how their families stand.
# From family sizes and the shared count: equal families are the identical mobject; a shared count equal to one
# family's size puts that builder's mobject inside the other's family (families are closed under submobjects);
# otherwise they only overlap. "Parent first" is the containing builder listed before the contained one.
rel3 = C.defaultdict(lambda: C.defaultdict(set))
for k, d in rows:
    L = d["leaves"]
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        if not (a["cls"] == b["cls"] == "_MethodAnimation"):
            continue
        if n == a["fam_n"] == b["fam_n"]:
            r = "identical mobject"
        elif n == b["fam_n"]:
            r = "inside the other's family, parent first"
        elif n == a["fam_n"]:
            r = "inside the other's family, child first"
        else:
            r = "families only overlap"
        rel3[r][pair_place(a, b)].add(k)
P("_MethodAnimation pairs in one play, by how their families stand, then by placement:")
for r in ("identical mobject", "inside the other's family, parent first", "inside the other's family, child first",
          "families only overlap"):
    allk = set().union(*rel3[r].values()) if rel3[r] else set()
    P(f"  {r}: {fv(allk)}")
    for p_, ks in sorted(rel3[r].items(), key=lambda x: -len(x[1])):
        P(f"    {p_}: {fv(ks)}")
