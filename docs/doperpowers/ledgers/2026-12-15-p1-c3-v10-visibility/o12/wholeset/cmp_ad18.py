"""Shape S (sa_all.py's rows) counted as AD18's named difference, and set beside AD18's population.out (K1, 2026-12-16).

AD18's population is a run record: V10's writers rider (the release's own mobjects shared by two Transform-family items
in one play), plays counted at run time (a play in a loop counts per iteration), 78 plays changing different
properties, 38 of them drawing differently by shape. Shape S is a static match over the whole owner set: play sites in
the source (a loop counts once), any two writers of one object or overlapping families, whatever properties they write.

    python3 cmp_ad18.py SA_ALL.py REFROOT REDRAW.py MANIM_PKG_DIR SA_OUT_DIR AD18_POPULATION.out
"""
import collections as C
import json
import os
import sys
import tempfile

SA, REFROOT, REDRAW, MANIM, SAOUT, POP = sys.argv[1:7]
src = open(SA).read()
g = {"__name__": "sa_pop"}
sys.argv = [SA, REFROOT, REDRAW, MANIM, tempfile.mkdtemp()]
exec(compile(src[:src.index("\nrows = []\n")], SA, "exec"), g)  # population and the copy-union, as sa_all.py has them
root, pk = g["root"], g["pk"]

rows = [json.loads(x) for x in open(os.path.join(SAOUT, "sa_all.jsonl"))]
S = [r for r in rows if r["shape"] == "S"]
DEF = ("same object", "group and member", "overlapping families")
UNK = "parts of one group"


def video(r):
    return r["file"].split("/")[0]


def count(rs):
    sc = {r["scene"] for r in rs}
    sites = {(r["file"], r["line"]) for r in rs}
    orig = {(f, ln) for f, ln in sites if not pk(f.split("/source/", 1)[-1])}
    seq = [r for r in rs if not any(w in ("Succession",) for w in r["wrappers"])]
    return (f"{len({root[s] for s in sc})} [{len(sc)}] scenes; {len(sites)} play sites "
            f"({len(orig)} without patch/repair copies); {len({video(r) for r in rs})} videos"
            + ("" if len(seq) == len(rs) else f"; {len({(r['file'], r['line']) for r in rs if r not in seq})} "
               "sites only through a Succession"))


def plays_of(rs):
    by = C.defaultdict(set)
    for r in rs:
        by[(r["file"], r["line"])].add(r["overlap"])
    return by


print("Shape S as AD18's named difference (a static shape match, play sites in the source)\n")
by = plays_of(S)
definite = [r for r in S if (r["file"], r["line"]) in {k for k, v in by.items() if v & set(DEF)}]
unknown_only = [r for r in S if (r["file"], r["line"]) in {k for k, v in by.items() if not v & set(DEF)}]
print("definite overlap (same object, group and member, overlapping families):", count(definite))
print("only parts of one group (overlap unknown statically):", count(unknown_only))
print("any:", count(S))
for ov in DEF:
    print(f"  {ov}:", count([r for r in S if r["overlap"] == ov]))

# AD18's 44 (and the 38 that differ by shape), by source line
ad = []
for ln in open(POP):
    p = ln.rstrip("\n").split("\t")
    if len(p) == 7 and p[0] != "video":
        ad.append(p)
print(f"\nAD18's listed plays: {len(ad)} run plays; differing by shape (not 'earlier changes ;'):",
      sum(1 for p in ad if "earlier changes ;" not in p[6]))
hit = C.Counter()
lines = []
for v, sc, f, play, site, pair, what in ad:
    fpath, line = site.rsplit(":", 1)
    key = (f"{v}/source/{fpath}", int(line))
    ovs = sorted(by.get(key, ()))
    differs = "earlier changes ;" not in what
    cls = "definite" if set(ovs) & set(DEF) else UNK if ovs else "not matched"
    hit[(differs, cls)] += 1
    lines.append(f"  {'38' if differs else '6 '}\t{v}\t{sc}\t{site}\t{play}\t{pair}\t-> {cls} {ovs if ovs else ''}")
print("by (in the 38, S's class), counting run plays:")
for (d, c), n in sorted(hit.items()):
    print(f"  {'in the 38' if d else 'agrees (6)'} / {c}: {n}")
sites38 = {(p[0], p[4]) for p in ad if "earlier changes ;" not in p[6]}
print(f"the 38 as distinct source sites: {len(sites38)}; their videos: {len({s[0] for s in sites38})}")
print("\n".join(sorted(set(lines))))
