"""C3's split of the static waits whose dt holder is off the list: before the holder's first entry, after it left for
good, or neither (never on the scene, or a mix). From the wait pass's records alone, by joining each wait's play index
to the off-scene spans of its scene's dt holders. python3 -I waits_split.py WAITS.jsonl CENSUS.jsonl"""
import json, sys, collections as C
census = {}
for l in open(sys.argv[2]):
    d = json.loads(l)
    if d["t"] == "scene":
        census[(d["video"], d["unit"], d["scene"])] = d["plays"]
sc, W, O = {}, [], C.defaultdict(list)
key = lambda d: (d["video"], d["unit"], d["scene"])
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene": sc[key(d)] = d
    elif d["t"] == "wait": W.append(d)
    elif d["t"] == "offscene" and d["dt"]: O[key(d)].append(d)
ok = {k for k, s in sc.items() if not (k in census and census[k] != s["plays"])}
SA = [w for w in W if key(w) in ok and w["static"] and w["A"]]
def split(w):
    p = w["play"]
    before = sum(1 for o in O[key(w)] if o["kind"] == "first_entry" and o["off_from"] <= p < o["on_at"])
    after = sum(1 for o in O[key(w)] if o["kind"] == "leaves_for_good" and o["off_from"] <= p)
    back = sum(1 for o in O[key(w)] if o["kind"] == "return" and o["off_from"] <= p < o["on_at"])
    rest = w["off"] - before - after - back
    if rest < 0:
        return "over-matched (records ambiguous)"
    kinds = [k for k, n in (("before first entry", before), ("after it left for good", after), ("away, to return", back),
                            ("never on (not tracked as entering or leaving)", rest)) if n]
    return kinds[0] if len(kinds) == 1 else "mix: " + " + ".join(kinds)
for name, ws in (("static while A holds", SA), ("  of those, with D at 30 fps", [w for w in SA if w["D30"]])):
    c = C.Counter(split(w) for w in ws)
    print(f"{name}: {len(ws)} waits")
    for k, n in c.most_common():
        sc_ = {key(w) for w in ws if split(w) == k}
        print(f"   {k}: {n} waits, {len(sc_)} scenes; e.g. " + ", ".join(
            f"{w['video']}/source/{w['line']} {w['scene']}" for w in [w for w in ws if split(w) == k][:3]))
