"""The scene-list model's first stop in each owner scene, from the ordered pass (playlist.py; release's skipping play),
under V3's table and under cumulative rows added to it. python3 -I playlist_summary.py PLAYLIST.jsonl TABLE.json DIFF.json
DIFF.json: the scenes whose play count differs from the census's full loop (left out, as in every skip pass)."""
import json, sys, collections as C
T = json.load(open(sys.argv[2]))
BASE = set(T["ported"])
GROUPS = set(T["group_kinds"]["ported"])
LEFT = {tuple(k) for k in json.load(open(sys.argv[3]))}
key = lambda d: (d["video"], d["unit"], d["scene"])
scenes, units, mods, nested = {}, [], [], set()
for l in open(sys.argv[1]):
    d = json.loads(l)
    t = d["t"]
    if t == "scene":
        scenes[key(d)] = d
    elif t == "unit":
        units.append(d)
    elif t == "module":
        mods.append(d)
    elif t == "succ":
        if any("Succession" in r["chain"] for r in d["successions"]):
            nested.add(key(d) + (d["play"],))
counted = {k: s for k, s in scenes.items() if k not in LEFT}
P = print
fv = lambda ks: f"{len(ks)} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
P("# the scene-list model's first stop, ordered pass (release's skipping play)")
P(f"population: {len(units)} files, {len({u['video'] for u in units})} videos, {len(scenes)} scenes; import failures "
  f"{sum(1 for m in mods if 'error' in m)}; units exiting non-zero {sum(1 for u in units if u.get('code'))}, late "
  f"{sum(1 for u in units if u.get('late'))}; the {len(LEFT & set(scenes))} play-count scenes left out: counted "
  f"{len(counted)} scenes, {sum(s['plays'] for s in counted.values())} plays; scenes raised "
  f"{sum(1 for s in counted.values() if s['error'])} (the model stops at the raise)")


def first_stop(k, s, ported, remove_stops):
    plays = 0
    for e in s["events"]:
        if e[0] == "play":
            _, idx, line, dur, leaves = e
            for cls, group, lag, i in leaves:
                if cls != "Wait" and cls not in ported:
                    return plays, "class " + cls
                if group is not None and group not in GROUPS:
                    return plays, "group " + group
            if k + (idx,) in nested:
                return plays, "Succession in a Succession"
            plays += 1
        else:
            m = e[1]
            if m == "add":
                continue
            if m == "remove" and not remove_stops:
                continue
            return plays, "edit " + m
    if s["error"]:
        return plays, "raised"
    return plays, None


ROWS = [("V3's table at 98b361fce", set()), ("+ Write + Create", {"Write", "Create"}), ("+ ShowPassingFlash", {"ShowPassingFlash"}),
        ("+ GrowArrow", {"GrowArrow"}), ("+ GrowFromCenter", {"GrowFromCenter"}), ("+ GrowFromEdge", {"GrowFromEdge"}),
        ("+ MoveAlongPath", {"MoveAlongPath"}), ("+ Rotate", {"Rotate"}), ("+ GrowFromPoint", {"GrowFromPoint"}),
        ("+ Transform (for scale)", {"Transform"})]
total = sum(s["plays"] for s in counted.values())
for remove_stops in (True, False):
    P(f"\n## self.remove between plays {'stops (before V5 Remove lands)' if remove_stops else 'modelled (once V5 Remove lands)'}")
    ported = set(BASE)
    for name, add in ROWS:
        ported |= add
        res = {k: first_stop(k, s, ported, remove_stops) for k, s in counted.items()}
        clear = [k for k, (n, why) in res.items() if why is None]
        reached = sum(n for n, _ in res.values())
        reasons = C.Counter((why.split(" ")[0] if why.startswith(("class", "edit", "group")) else why) for _, why in res.values() if why)
        top = C.Counter(why for _, why in res.values() if why).most_common(6)
        hist = C.Counter()
        for k, (n, why) in res.items():
            if why:
                hist["0" if n == 0 else "1-2" if n <= 2 else "3-5" if n <= 5 else "6-10" if n <= 10 else ">10"] += 1
        P(f"  {name}: no stop in {fv(clear)}; plays before the first stop {reached} of {total} ({100*reached/total:.1f}%)")
        P(f"     first stops by kind {dict(reasons)}; commonest {top}")
        P(f"     plays modelled before the stop, in stopped scenes: {dict(sorted(hist.items()))}")
P("\nNot visible here, so each 'no stop' is an upper bound: a .animate chain's layout call, Write's reverse=True (a "
  "Write counts as unported until its row), a plain Group added whose subjects are not kept, an empty or "
  "presence-declaring group, a raise while applying, the frame limit.")
