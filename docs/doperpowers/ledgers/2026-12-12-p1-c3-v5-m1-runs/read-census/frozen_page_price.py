"""The frozen stage page's price under r25 (rule 2 at rows 1, 2 and 5), exact (V10 for C3, 2026-12-13): run6_summary's
page-list admission with the frozen page's additions. Counted from a run of each scene (run6-r25.jsonl).

    python3 frozen_page_price.py <census-reads dir> > frozen-page-price.out
"""
import collections as C, contextlib, io, os, sys

os.chdir(sys.argv[1])
sys.argv = ["run6_summary.py", "run6-r25.jsonl", "reads5.jsonl", "page-admissions.json"]
ns = {"__name__": "run6_summary"}
with contextlib.redirect_stdout(io.StringIO()):
    exec(open("run6_summary.py").read(), ns)
admitted, cellb, R6 = ns["admitted"], ns["cellb"], ns["R6"]
ADD = {("7", p, "-") for p in ("O", "C", "A", "F")} | {("2", "C", "ReplacementTransform"),
                                                       ("5", "C", "ReplacementTransform")}
ADD_CLASSES = {"Write", "GrowFromCenter"}
KEEP_REFUSED = {("3e", "O", "MoveAlongPath"), ("2", "C", "GrowFromEdge"), ("5", "C", "GrowFromEdge")}


def frozen(cell):
    row, ph, cls = cell
    if cell in KEEP_REFUSED:
        return False
    if row in ns["AADM"]:
        return True
    if row in ns["AREF"] or row == "3?" or ph in ns["RPH"]:
        return False
    if cell in ADD or cls in ADD_CLASSES:
        return True
    return admitted(cell, "page list")


def line(buckets):
    out = {}
    for k, cb in cellb.items():
        ref = {(r, p, c) for (r, p, c, b), v in cb.items() if v and b in buckets and not frozen((r, p, c))}
        if ref:
            out[k] = ref
    return out


print("the frozen stage page under r25: the page list (pins today and the census list) with row 7 at O, C, A, F,")
print("Write and GrowFromCenter, ReplacementTransform at 2/C and 5/C admitted; phase 'other' (row 7 there too),")
print("MoveAlongPath at 3e/O and GrowFromEdge at 2/C and 5/C refused; every always-refused row refused.")
print("counted from a run of each scene (run 6 with r25's lines for its 202 scenes)\n")
for lab, bk in (("K only", ("K",)), ("K or R", ("K", "R"))):
    L = line(bk)
    print(f"{lab}: {len(L)} of {len(R6)} core scenes ({100 * len(L) / len(R6):.1f}%)")
    sets_ = C.Counter(tuple(sorted({r for r, _p, _c in v})) for v in L.values())
    print("   refused sets (rows): " + "; ".join(f"{', '.join(s)} {n}" for s, n in sets_.most_common()))
    cls_ = C.Counter(c for v in L.values() for c in {c for _r, _p, c in v})
    print("   scenes by the classes of their refused cells: " + "; ".join(f"{c} {n}" for c, n in cls_.most_common()))
    cells_ = C.Counter(c for v in L.values() for c in v)
    print("   refused cells (scenes): " + "; ".join(f"{'/'.join(c)} {n}" for c, n in cells_.most_common(30)))
    print()
