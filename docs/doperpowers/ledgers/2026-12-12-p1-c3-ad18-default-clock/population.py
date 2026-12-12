"""AD18's population, a shape match over V10's writers record (writers.jsonl, the ordered pass's WRITERS rider):
plays where two Transform-family items share a member and their changed properties differ (the 78), and those where
the later-listed changes none of the properties the earlier changes (the 44: the per-property result differs from the
release's, by shape). Same filter as writers-summary.out (the 407 play-count scenes left out)."""
import collections as C
import json
import sys

def provenance(paths):
    """The record's provenance line: each input file's sha256 and line count, and the release it was recorded under."""
    import hashlib
    out = []
    for p in paths:
        h, n = hashlib.sha256(), 0
        with open(p, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
                n += chunk.count(b"\n")
        out.append(f"{p.rsplit('/', 1)[-1]} {n} lines sha256 {h.hexdigest()}")
    print("records made under the pinned Manim CE 0.20.1:", "; ".join(out))


V = sys.argv[1]
provenance([V + "/writers.jsonl"])
LEFT = {tuple(k) for k in json.load(open(V + "/playcount-diff.json"))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])  # noqa: E731
video = unit = None
rows = []
for line in open(V + "/writers.jsonl"):
    d = json.loads(line)
    if d["t"] == "module":
        video, unit = d.get("video"), d.get("unit")
    if d["t"] == "writers":
        d.setdefault("video", video)
        d.setdefault("unit", unit)
        if key(d) not in LEFT:
            rows.append(d)
place = lambda l: "top" if not l["chain"] else ("Succession" if any(c[0] == "Succession" for c in l["chain"]) else "group")  # noqa: E731
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"  # noqa: E731
t78, t44, lines44, pairplays = set(), set(), [], C.defaultdict(set)
for d in rows:
    k = key(d) + (d["play"],)
    L = d["leaves"]
    td, hidden = False, []
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        if a["transform"] and b["transform"] and isinstance(a.get("props"), list) and isinstance(b.get("props"), list) \
                and set(a["props"]) != set(b["props"]):
            td = True
            if not set(b["props"]) & set(a["props"]):
                hidden.append((a, b, n))
    if not td:
        continue
    t78.add(k)
    if hidden:
        t44.add(k)
        seen = set()
        for a, b, n in hidden:
            pc = (a["cls"], b["cls"])
            pairplays[pc].add(k)
            if pc + (place(a), place(b)) in seen:
                continue
            seen.add(pc + (place(a), place(b)))
            lines44.append(f"{k[0]}\t{k[2]}\t{k[1]}\tplay {k[3]}\t{d['line']}\t{a['cls']} ({place(a)}) -> {b['cls']} "
                           f"({place(b)})\tearlier changes {','.join(sorted(a['props']))}; the later-listed changes "
                           f"{','.join(sorted(b['props'])) or 'nothing'} and sets the shared member whole, so the "
                           f"earlier's {','.join(sorted(a['props']))} does not show")
print(f"the 78: {fv(t78)}")
print(f"the 44: {fv(t44)}")
print("the 44 by class pair (earlier, later), a play counted under each pair it holds:")
for pc, ks in sorted(pairplays.items(), key=lambda x: -len(x[1])):
    print(f"  {pc[0]} -> {pc[1]}: {fv(ks)}")
print("\nvideo\tscene\tfile\tplay\tline\tpair (place)\twhat differs by shape")
for ln in sorted(lines44):
    print(ln)
