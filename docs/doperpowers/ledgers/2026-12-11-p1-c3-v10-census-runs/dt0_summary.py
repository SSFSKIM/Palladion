"""Summary of the dt-0 rider's records (playlist.py with DT0=1, through drive.py): python3 -I dt0_summary.py OUT.jsonl"""
import collections as C, json, sys

LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))} if len(sys.argv) > 2 else set()
recs, scenes, units, dsc = [], {}, set(), []
for line in open(sys.argv[1]):
    d = json.loads(line)
    k = (d.get("video"), d.get("unit"), d.get("scene"))
    if k in LEFT and d["t"] in ("dt0", "dt0scene", "dt0reach", "scene"):
        continue
    if d["t"] == "dt0":
        recs.append(d)
    elif d["t"] == "dt0scene":
        dsc.append(d)
    elif d["t"] == "scene":
        scenes[k] = d
    elif d["t"] == "unit":
        units.add((d["video"], d["unit"]))


def svf(rs):
    ks = {(r.get("video"), r.get("unit"), r["scene"]) for r in rs}
    return f"{len(rs)} plays; {len(ks)} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"


print(f"population: {len(scenes)} scenes, {len(units)} files, {len({k[0] for k in scenes})} videos, the {len(LEFT)} play-count scenes left out "
      f"({sum(1 for s in scenes.values() if s.get('error'))} scenes ended in an error)")
tot = C.Counter()
for d in dsc:
    for f in ("with_updaters", "authored", "candidates", "structural_any"):
        tot[f] += d[f]
print(f"plays with an updater on the scene at begin: {tot['with_updaters']}; of them a family changed member count across begin: {tot['structural_any']}")
print(f"  with an animation whose begin writes its family (authored start): {tot['authored']}; and a live updater (candidates): {tot['candidates']}")
print(f"candidates recorded: {svf(recs)}; structural among them: {sum(r['structural'] for r in recs)}")
oc = C.Counter(r["outcome"] for r in recs)
print("outcomes:", dict(oc))
for o in ("timeout", "raise", "died"):
    for r in recs:
        if r["outcome"] == o:
            print(f"  {o}: {r.get("video")}/{r.get("unit")} {r['scene']} play {r['play']}: {r.get('why')}")
dif = [r for r in recs if r["outcome"] == "differs"]
print(f"differs after dt 0: {svf(dif)}")
print(f"  persists (frame 1 or the end): {svf([r for r in dif if r.get('persists')])}")
print(f"  one frame: {svf([r for r in dif if not r.get('persists')])}")
print(f"  structural among them (S could not put back new members): {sum(r['structural'] for r in dif)}")
by = C.defaultdict(list)
for r in dif:
    for c in set(r.get("by") or []):
        by[c].append(r)
print("  by animation class (a play counts under each class whose swap alone differs):")
for c, rs in sorted(by.items(), key=lambda x: -len(x[1])):
    print(f"    {c}: {svf(rs)}; persists {sum(1 for r in rs if r.get('persists'))}")
u = C.Counter()
for r in dif:
    for x in r.get("updaters") or []:
        u[("dt" if x["dt"] else "no dt", "persists" if x["persists"] else "one frame")] += 1
print("  updaters whose holder or state differs:", {" / ".join(k): v for k, v in sorted(u.items())})
ud = [r for r in dif if any(x["dt"] for x in r.get("updaters") or [])]
un = [r for r in dif if any(not x["dt"] for x in r.get("updaters") or [])]
print(f"  plays with a dt updater differing: {svf(ud)}; persists {sum(1 for r in ud if any(x['dt'] and x['persists'] for x in r['updaters']))}")
print(f"  plays with a no-dt updater differing: {svf(un)}; persists {sum(1 for r in un if any((not x['dt']) and x['persists'] for x in r['updaters']))}")
rd = [r for r in recs if r["reach_dt"]]
rn = [r for r in recs if r["reach_nodt"]]
print(f"reach bound (C3's): plays with a dt updater reaching an authored family: {svf(rd)}; no-dt: {svf(rn)}")
print(f"  differing plays outside the reach bound: {sum(1 for r in dif if not (r['reach_dt'] or r['reach_nodt']))}")
errs = [e for d in dsc for e in d["errors"]]
print(f"rider errors in the parent (play left uncounted): {len(errs)}", C.Counter(e.split(':')[1].strip() if ':' in e else e for e in errs).most_common(5))
ms = [r["ms"] for r in recs]
print(f"cost: {len(ms)} candidates, {sum(ms)/1000:.1f} s in children, {sum(ms)/max(1,len(ms)):.0f} ms per candidate; "
      f"parent rider seconds {sum(d['seconds'] for d in dsc):.1f}")
reach = []
for line in open(sys.argv[1]):
    d = json.loads(line)
    if (d.get("video"), d.get("unit"), d.get("scene")) in LEFT:
        continue
    if d["t"] == "dt0reach":
        reach.append(d)
print("reach bound by animation class (upper bound; plays where a live updater can reach the leaf's mobject or its target):")
cls = C.defaultdict(lambda: [[], [], [], []])
for d in reach:
    for c, row in d["by"].items():
        for i in range(4):
            if row[i]:
                cls[c][i].append(d)
names = ("mobject/dt", "mobject/no dt", "target/dt", "target/no dt")
for c, sides in sorted(cls.items(), key=lambda x: -max(len(s) for s in x[1])):
    print(f"  {c}: " + "; ".join(f"{names[i]} {svf(sides[i])}" for i in range(4) if sides[i]))
