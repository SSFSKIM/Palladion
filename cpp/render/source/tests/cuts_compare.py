#!/usr/bin/env python3
"""The list of the cuts (a throwaway branch): the lowering with and without aligned runs. python3 cuts_compare.py DIR
DIR has raw-r{0,1}-x{1,12} of cuts_matrix.py --parts runs. Beside the composite's own pass nothing may differ."""
import collections, concurrent.futures as cf, gzip, json, pathlib, re, sys
D = pathlib.Path(sys.argv[1])
def lines(p):
    for l in gzip.open(p, "rt"):
        r = json.loads(l)
        if r["arm"] == "mac": yield r
def one(name):
    out, odd, seen = {}, collections.Counter(), collections.Counter()
    for rate in (1, 12):
        for a, b in zip(lines(D / f"raw-r0-x{rate}" / name), lines(D / f"raw-r1-x{rate}" / name), strict=True):
            k = tuple(a[x] for x in ("scene", "how", "frame", "w", "h", "steps"))
            assert k == tuple(b[x] for x in ("scene", "how", "frame", "w", "h", "steps"))
            seen["instances"] += 1
            if a.get("error") or b.get("error"):
                if a.get("error") != b.get("error"): odd["another refusal"] += 1
                seen["refused alike"] += 1
                continue
            pa, pb = ([p for p in x["passes"] if p["pass"] != "coverage2d.compose"] for x in (a, b))
            ca, cb = ([p for p in x["passes"] if p["pass"] == "coverage2d.compose"] for x in (a, b))
            if pa != pb or a["runs"] != b["runs"] or a["fits"] != b["fits"] or a["units"] != b["units"] or a["over_bound_chunks"] != b["over_bound_chunks"]: odd["another pass differs"] += 1
            sa, sb = sum(p["sites"] for p in ca), sum(p["sites"] for p in cb)
            if a["pass_sites"] - sa != b["pass_sites"] - sb: odd["passes elsewhere"] += 1
            if not ca:
                seen["no composite pass"] += 1
                if a["print"] != b["print"]: odd["a print without the pass differs"] += 1
            elif sa == sum(p["works"] for p in ca):
                seen["composite uncut"] += 1
                if a["print"] != b["print"]: odd["an uncut print differs"] += 1
            else: seen["composite cut"] += 1
            if sb > sa: odd["more chunks"] += 1
            if [p["finest_ps"] for p in ca] != [p["finest_ps"] for p in cb]: odd["another finest"] += 1
            if any(p["over"] != q["over"] for p, q in zip(ca, cb)): odd["another over-bound"] += 1
            if ca and "publish" not in a["how"] and "ids" not in a["how"] and "film" not in a["how"] and "tier0" not in a["how"]:
                o = out.setdefault((a["scene"], a["h"], a["steps"], rate), [0, 0, 0, 0, 0, 0, None])
                o[0] += 1
                o[1] += sa
                o[2] += sb
                if sa > o[3]: o[3], o[4], o[6] = sa, sb, (a["frame"], round(sum(p["sum_ps"] for p in ca) / 1e9, 1), [p["most"] for p in ca], [p["most"] for p in cb])
                o[5] = max(o[5], sb)
    return out, odd, seen
if __name__ == "__main__":
    out, odd, seen = {}, collections.Counter(), collections.Counter()
    with cf.ProcessPoolExecutor(24) as pool:
        for o, d, s in pool.map(one, sorted(p.name for p in (D / "raw-r0-x1").glob("*.runs.jsonl.gz"))): out |= o; odd += d; seen += s
    print("seen", dict(seen)); print("differs", dict(odd))
    print("scene | h | steps | rates / | frames | chunks before, mean | after, mean | the most before | after there | the most after | (frame, estimate ms, units a chunk before, after)")
    for k, o in sorted(out.items(), key=lambda i: -i[1][3]):
        if o[3] > k[2]: print(*k, o[0], round(o[1] / o[0], 1), round(o[2] / o[0], 1), *o[3:6], o[6], sep=" | ")
