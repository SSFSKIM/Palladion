"""The table of the design from what `measure.py` found: `python3 whole.py <out.json>`. Three numbers are the lower quarter, the middle and the upper quarter; seconds, degrees, legs."""
import json, sys, numpy as np
rows = json.load(open(sys.argv[1]))
q = lambda v, f=".2f": " / ".join(f"{x:{f}}" for x in np.percentile(v, (25, 50, 75))) if len(v) else "-"
ok = lambda x: all(p in x and .8 < x[p + " by"] / x["angle"] < 1.3 for p in ("head", "chest", "first", "second")) and x["went"] < .4
W = [x for x in rows if ok(x) and x["dip"] < .12]
print("whole turns", len(W))
for lo, hi in ((25, 60), (60, 110), (110, 215)):
  for f, t in ((0, .7), (.7, 1.1), (1.1, 3)):
    r = [x for x in W if lo <= x["angle"] < hi and f <= x["hips"][2] - x["hips"][0] < t]
    if len(r) < 4: print(lo, hi, f, t, len(r)); continue
    T = lambda x: x["hips"][2] - x["hips"][0]
    print(f"== {lo}-{hi} deg in {f}-{t} s: {len(r)}; files {sorted({x['file'].split('_')[0] for x in r})}")
    print("   head half before hips half", q([x["hips"][1] - x["head"][1] for x in r]), " chest", q([x["hips"][1] - x["chest"][1] for x in r]), "| head begins before", q([x["hips"][0] - x["head"][0] for x in r]))
    s = [[u for u in x["steps"] if abs(u[3]) > 12] for x in r]
    print("   steps", q([len(u) for u in s], ".1f"), " first off at share", q([(u[0][0] - x["hips"][0]) / T(x) for u, x in zip(s, r) if u]), " down", q([(u[0][1] - x["hips"][0]) / T(x) for u, x in zip(s, r) if u]), " second off", q([(u[1][0] - x["hips"][0]) / T(x) for u, x in zip(s, r) if len(u) > 1]), "down", q([(u[1][1] - x["hips"][0]) / T(x) for u, x in zip(s, r) if len(u) > 1]))
    print("   turned by a step", q([abs(v[3]) for u in s for v in u], ".0f"), "| ahead head", q([x["head ahead"] for x in r], ".0f"), "chest", q([x["chest ahead"] for x in r], ".0f"), "hips", q([x["hips ahead"] for x in r], ".0f"), " first on its side", np.mean([u[0][2] == "first" for u in s if u]).round(2), " dip", q([x["dip"] for x in r]))
G = [x for x in rows if "head" in x and "chest" in x and x["head by"] > 20 and all(p not in x or abs(x[p + " by"]) < 6 for p in ("first", "second")) and not [s for s in x["steps"] if abs(s[3]) > 8]]
print("glances, feet still", len(G))
for lo, hi in ((20, 35), (35, 55), (55, 80), (80, 130)):
    r = [x for x in G if lo <= x["head by"] < hi]
    if len(r) > 3: print(lo, hi, len(r), "chest by", q([x["chest by"] for x in r], ".0f"), "hips by", q([x["hips by"] for x in r], ".0f"), "chest half after head", q([x["chest"][1] - x["head"][1] for x in r]), "head takes", q([x["head"][2] - x["head"][0] for x in r]))
