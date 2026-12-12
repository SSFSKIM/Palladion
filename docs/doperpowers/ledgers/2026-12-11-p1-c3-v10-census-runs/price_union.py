"""The plays part 1 refuses under frame_clock="manim" (its price), by rule and as a union, over playlist-shapes.py's
record (V10 for C3, 2026-12-12).  python3 -I price_union.py SHAPES.jsonl DIFF.json WR.jsonl

WR.jsonl is the extended-writers run 2 record (playlist-wr.py, WRITERS=3: per-leaf reads by role and the read/write
pairs), joined to SHAPES.jsonl by (video, file, scene, play); the two riders list a play's leaves in the same order
(checked: all 372 of WR's plays align by count and class)."""
import json, sys, collections as C
LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
EPS = 1e-9
COMPOSITES = {"Flash", "ShowPassingFlashWithThinningStrokeWidth", "Circumscribe", "Broadcast"}
REM = {"FadeOut", "Uncreate", "RemoveTextLetterByLetter", "UntypeWithCursor", "ShowPassingFlash",
       "ShowPassingFlashWithThinningStrokeWidth", "Broadcast"}
WRX = {}
for l in open(sys.argv[3]):
    d = json.loads(l)
    if d["t"] == "wx":
        WRX[key(d) + (d["play"],)] = d
plays, rows = set(), {}
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene" and key(d) not in LEFT:
        plays.update(key(d) + (e[1],) for e in d.get("events") or [] if e[0] == "play")
    elif d["t"] == "shape" and key(d) not in LEFT:
        rows[key(d) + (d["play"],)] = d
        d["_wr"] = WRX.get(key(d) + (d["play"],))


def groups(n, out, parent=None):
    if "m" in n:
        out.append((n, parent))
        for c in n["m"]:
            groups(c, out, n)
    return out


def leaves(n, out, chain=()):
    if "m" in n:
        for c in n["m"]:
            leaves(c, out, chain + (n,))
    else:
        out.append((n, chain))
    return out


RULES = C.OrderedDict()
UNCOUNTED = C.OrderedDict()
AUX = C.OrderedDict()
def rule(name):
    def deco(fn):
        RULES[name] = fn
        return fn
    return deco


@rule("two writers of one family (the 232: a mobject-family or extended-footprint pair)")
def r232(d, gs, ls):
    return bool(d["old"] or d["x"])


@rule("nesting: a group with a group member at any depth")
def rnest(d, gs, ls):
    return any(p is not None for _, p in gs)


@rule("a Succession with a remover before its last member (removers by the release's class default)")
def rrem(d, gs, ls):
    for g, _ in gs:
        if g["k"] == "Succession":
            rem = [m["c"] in REM for m in g["m"]]
            if any(rem[:-1]):
                return True
    return False


@rule("a composite (Flash, ShowPassingFlashWithThinningStrokeWidth, Circumscribe, Broadcast) beside a longer item")
def rcomp(d, gs, ls):
    top = d["top"]
    if len(top) < 2:
        return False
    for t in top:
        if t.get("c") in COMPOSITES and any(o is not t and o["e"] > t["e"] + EPS for o in top):
            return True
    return False


@rule("three or more groups side by side in the play's parallel (top-level items that are groups; at most two admitted)")
def rthree(d, gs, ls):
    return sum(1 for t in d["top"] if "m" in t) >= 3


sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
try:
    from v1_predicates import add_rules  # V1's short-item predicates, written against this record
    add_rules(rule, EPS, UNCOUNTED, AUX, rows)
except ImportError as e:
    if e.name != "v1_predicates":
        raise

hit = C.defaultdict(set)
for k, d in rows.items():
    gs = [g for t in d["top"] for g in groups(t, [])]
    ls = [x for t in d["top"] for x in leaves(t, [])]
    for name, fn in RULES.items():
        r = fn(d, gs, ls)
        if r:
            hit[name].add(k)
P = print
P("# The plays part 1 refuses under frame_clock=\"manim\", by rule and as a union: a RUN read by structure, not a shape match:")
P("# shapes5.jsonl, playlist-shapes5.py's WRITERS=5 record of every play's tree in the pinned release with each leaf's lag ratio,")
P("# painting members, rate function and its receiver family's updaters, joined to the extended-writers run 2 record (reads).")
P(f"# Denominator: {fv(plays)} (every play begun; play-count scenes and the 23 exit-1 files left out).")
P("# TransformMatchingTex (refused on both clocks: no SDK class), Blink and ChangeSpeed (0 plays) are not in the price.")
in232 = hit[next(iter(RULES))]
exact = [n for n in RULES if not n.startswith("UPPER BOUND") and "(PROXY)" not in n]
proxy = [n for n in RULES if "(PROXY)" in n]
P("## Each rule (exact lines first; an UPPER BOUND line is labelled and enters only the ceiling)")
for name in RULES:
    ks = hit[name]
    P(f"- {name}: {fv(ks)}; inside the 232: {len(ks & in232)}; only this rule: {len(ks - set().union(*(hit[n] for n in RULES if n != name)))}")
for name, (k_, why) in UNCOUNTED.items():
    P(f"- UNCOUNTED {name}: {why}; upper bound from this record: {fv(k_)}")
u = set().union(*(hit[n] for n in exact))
P(f"FLOOR, the union of the exact lines: {fv(u)}; {100 * len(u) / len(plays):.2f}% of plays, "
  f"{len({k[0] for k in u})} of {len({k[0] for k in plays})} videos; inside the 232: {len(u & in232)}")
up = u.union(*(hit[n] for n in proxy))
P(f"WITH THE PROXY LINES (G1, G2) added to the floor: {fv(up)}; {100 * len(up) / len(plays):.2f}% of plays, "
  f"{len({k[0] for k in up})} of {len({k[0] for k in plays})} videos")
ceil = u.union(*(hit[n] for n in RULES if n not in exact))
P(f"CEILING, with the proxy and upper-bound lines: {fv(ceil)}; {100 * len(ceil) / len(plays):.2f}% of plays, "
  f"{len({k[0] for k in ceil})} of {len({k[0] for k in plays})} videos")
allu = ceil.union(*(k_ for k_, _ in UNCOUNTED.values()))
P(f"(with every uncounted line at its upper bound as well: {fv(allu)}; {100 * len(allu) / len(plays):.2f}% of plays)")
P("")
for name, (ks, why) in AUX.items():
    P(f"{name}: {why}" if name.startswith("the proxy") else f"{name}: {fv(ks)}; {why}")
