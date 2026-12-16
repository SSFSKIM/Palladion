import json, sys, collections
sys.path.insert(0, "harness")
from summarize import case_verdict
def rows(p):
    return json.load(open(p)) if p.endswith(".json") else [json.loads(l) for l in open(p) if l.strip()]
def v(r):
    x, why = case_verdict(r)
    if x == "visibly different" and r["pop"] == "oracle": x = "visible (oracle)"
    return x
a = [r for r in rows(sys.argv[1]) if r["pop"] == "oracle"]; b = {(r["case"], r["family"]): r for r in rows(sys.argv[2])}
fam = collections.defaultdict(lambda: [collections.Counter(), collections.Counter()])
ch = []
for r in a:
    r2 = b[(r["case"], r["family"])]
    fam[r["family"]][0][v(r)] += 1; fam[r["family"]][1][v(r2)] += 1
    if v(r) != v(r2) or ((r.get("measure") or {}).get("max_px") != (r2.get("measure") or {}).get("max_px")):
        m, m2 = r.get("measure") or {}, r2.get("measure") or {}
        s2 = r2.get("stands") if isinstance(r2.get("stands"), dict) else {}
        ch.append((r["family"][-40:], r["case"], v(r), m.get("max_px"), m.get("frames_over_1px"), "->", r2.get("clock"), v(r2), m2.get("max_px"), m2.get("frames_over_1px"), s2.get("family", "")[-40:]))
clk = collections.Counter(r.get("clock") for r in b.values())
print("clocks", dict(clk))
for f, (x, y) in fam.items(): print(f[-60:], dict(x), "->", dict(y))
print("changed", len(ch))
for c in ch: print(*c)
