"""Per-term deltas (Typst - LaTeX, em) for given ids of a compare.py workdir."""
import json, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import term_boxes
wd = sys.argv[1]
ids = sys.argv[2:]
texs = {json.loads(l)["id"]: json.loads(l)["tex"] for l in open(os.path.join(wd, "sample.jsonl"))}
typ = {json.loads(l)["id"]: json.loads(l) for l in open(os.path.join(wd, "typst.jsonl"))}
lat = {json.loads(l)["id"]: json.loads(l) for l in open(os.path.join(wd, "latex.jsonl"))}
for i in ids:
    t, l = typ[i]["r"], lat[i]
    terms = t["terms"]
    def tk(it):
        if it["l0"] is None: return None
        for k, (a, b, _) in enumerate(terms):
            if a <= it["l0"] < b: return k
    tc = term_boxes(t["items"], tk); lc = term_boxes(l["items"], lambda it: it["term"])
    print(i, repr(texs[i][:70]), "W typst %.2f latex %.2f" % (t["width"], l["width"]), t["typst"][:80])
    b = texs[i].encode()
    for k, (a, e, kind) in enumerate(terms):
        if k in tc and k in lc:
            print("   %-22s dx=%+.3f dy=%+.3f" % (b[a:e].decode()[:22], tc[k][0] - lc[k][0], tc[k][1] - lc[k][1]))
        else:
            print("   %-22s missing typst=%s latex=%s" % (b[a:e].decode()[:22], k in tc, k in lc))
