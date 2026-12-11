"""The remove rerun (C3's split question), every frame through the release's loop. For each `Scene.remove` of a
changed family's strict member or of its owner: whether the object stands on the scene's own list, whether it is a
padding copy the alignment made, the scene-list member that held it, and what the list gains in its place.
python3 -I removes_summary.py REMOVES.jsonl"""
import json, sys, collections as C
S = [json.loads(l) for l in open(sys.argv[1])]
sp = [d for d in S if d["t"] == "split"]
sc = [d for d in S if d["t"] == "scene"]
key = lambda d: (d["video"], d["unit"], d["scene"])
P = print
P(f"# remove rerun, every frame through the release's loop: {len({d['unit'] + d['video'] for d in S if d['t'] == 'unit'})} units, "
  f"{len(sc)} scenes, raised {sum(1 for d in sc if d['error'])}")
P(f"removes of a changed family's member or owner: {len(sp)} in {len({key(d) for d in sp})} scenes")
def cls(d):
    if d["kind"] == "owner":
        return "owner itself" + (" (on the list)" if d["on_list"] else f" (inside {d['top']})")
    if d["on_list"]:
        return "member, on the list in its own right (no split)"
    if d["top"] is None:
        return "member, not in the scene at all (nothing to remove)"
    return "member inside " + ("the owner" if d["top"] == "owner" else "another list member" + (" of the family" if d["top_in_family"] else ""))
c = C.Counter(cls(d) for d in sp)
for k, n in c.most_common():
    P(f"  {k}: {n}")
spl = [d for d in sp if d["kind"] == "member" and not d["on_list"] and d["top"] is not None]
calls = {}
for d in spl:
    calls.setdefault((key(d), d["call"]), d)
P(f"\nsplits ({len(spl)} removed objects in {len(calls)} remove calls; a call's gains counted once): the removed member a padding copy {sum(d['x_padding'] for d in spl)}; "
  f"the list gains {sum(d['inserted'] for d in calls.values())} members in place of the holders, "
  f"{sum(d['inserted_padding'] for d in calls.values())} of them padding copies ({sum(d['inserted_padding_with_points'] for d in calls.values())} with points), "
  f"{sum(d['inserted_with_points'] for d in calls.values())} with points")
P(f"  between plays {sum(1 for d in spl if not d['in_play'])}, inside a play {sum(1 for d in spl if d['in_play'])} "
  f"(by {dict(C.Counter(c for d in spl if d['in_play'] for c in set(d['by'])))})")
P("\nby scene:")
rows = C.defaultdict(list)
for d in sp:
    rows[key(d)].append(d)
for k in sorted(rows):
    ds = rows[k]
    lines = C.Counter((d["line"], cls(d)) for d in ds)
    P(f"  {k[0]}/source/{k[1]} {k[2]}: {len(ds)} removes, through {sorted({d['first_cls'] + ' at ' + d['first_line'] for d in ds})}")
    for (l, kd), n in sorted(lines.items()):
        dd = [d for d in ds if d["line"] == l and cls(d) == kd]
        one = {d["call"]: d for d in dd}.values()
        ins = sum(d["inserted"] for d in one); pad = sum(d["inserted_padding"] for d in one); xp = sum(d["x_padding"] for d in dd)
        P(f"     {l}: {n} x {kd} in {len(one)} calls; removed padding {xp}; list gains {ins} ({pad} padding)")
