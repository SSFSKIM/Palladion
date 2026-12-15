"""Copies among the core scenes (V10 for C3, 2026-12-14; main's rule: every scene count gives distinct scenes, the
headline, and files counted with their copies). Two rules, and their union:
  (i)  the scene class's source identical after normalising whitespace (every run of whitespace one space; comments
       kept), in any unit of any video;
  (ii) the same video and the same class name, one of the two files under a patch/ or repair/ directory.
Distinct scenes are the components of the union; each keeps its latest copy (the unit file's mtime in the reference
set; ties: patch/ over repair/ over the base file). A shape count, from the files.

    python3 copies.py <REFROOT> run6.jsonl > copies.out   (writes copies.json beside it)"""
import ast, collections as C, hashlib, json, os, re, sys

REF, R6 = sys.argv[1], sys.argv[2]
core = []
for line in open(R6):
    d = json.loads(line)
    if d.get("t") == "reads" and "video" in d:
        core.append((d["video"], d["unit"], d["scene"]))
src, mt, miss = {}, {}, []
for k in core:
    v, u, s = k
    p = os.path.join(REF, v, "source", u)
    try:
        text = open(p).read()
        node = next(n for n in ast.walk(ast.parse(text)) if isinstance(n, ast.ClassDef) and n.name == s)
        seg = ast.get_source_segment(text, node)
        src[k] = hashlib.sha256(re.sub(r"\s+", " ", seg).strip().encode()).hexdigest()
        mt[k] = os.path.getmtime(p)
    except Exception as ex:  # noqa: BLE001
        miss.append((k, type(ex).__name__))
kind = lambda u: "patch" if "patch/" in u else "repair" if "repair/" in u else "base"  # noqa: E731
par = {k: k for k in core}


def find(x):
    while par[x] != x:
        par[x] = par[par[x]]
        x = par[x]
    return x


def union(a, b):
    par[find(a)] = find(b)


by_src, by_vs = C.defaultdict(list), C.defaultdict(list)
for k in core:
    if k in src:
        by_src[src[k]].append(k)
    by_vs[(k[0], k[2])].append(k)
r1, r2 = set(), set()
for g in by_src.values():
    for a in g[1:]:
        union(a, g[0])
        r1.add(frozenset((a, g[0])))
for g in by_vs.values():
    for i, a in enumerate(g):
        for b in g[i + 1:]:
            if "base" != kind(a[1]) or "base" != kind(b[1]):
                union(a, b)
                r2.add(frozenset((a, b)))
comp = C.defaultdict(list)
for k in core:
    comp[find(k)].append(k)
rank = {"patch": 2, "repair": 1, "base": 0}
kept = [max(g, key=lambda k: (mt.get(k, 0), rank[kind(k[1])], k[1])) for g in comp.values()]
in1 = {k for p in r1 for k in p}
in2 = {k for p in r2 for k in p}
extra = lambda pairs: len({k for p in pairs for k in p}) - len({find(k) for p in pairs for k in p})  # noqa: E731
r2_diff = sum(1 for p in r2 if len({src.get(k) for k in p}) > 1)
cross = sum(1 for g in by_src.values() if len({k[0] for k in g}) > 1)
print(f"core scenes (files counted with their copies) {len(core)}; distinct under (i) or (ii): {len(comp)}; "
      f"copies dropped {len(core) - len(comp)}; unreadable {len(miss)} {miss[:5]}")
print(f"(i) same class source (whitespace normalised): {len(r1)} pairs over {len(in1)} files, "
      f"{len({src[k] for k in in1})} sources; groups spanning videos {cross}")
print(f"(ii) same video and class, one under patch/ or repair/: {len(r2)} pairs over {len(in2)} files; "
      f"of those pairs, sources differing {r2_diff}")
print(f"overlap: files in both (i) and (ii) {len(in1 & in2)}; in (i) only {len(in1 - in2)}; in (ii) only {len(in2 - in1)}")
print(f"kept copy by kind: {dict(C.Counter(kind(k[1]) for k in kept))}; components of size >1: "
      f"{sum(1 for g in comp.values() if len(g) > 1)}")
json.dump({"kept": sorted(map(list, kept)), "components": sorted(sorted(map(list, g)) for g in comp.values() if len(g) > 1)},
          open(os.path.join(os.path.dirname(os.path.abspath(R6)), "copies.json"), "w"))
