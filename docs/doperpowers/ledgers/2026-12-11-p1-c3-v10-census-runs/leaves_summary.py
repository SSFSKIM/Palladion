"""The leaves pass, under the release's skipping play: plays with two or more `.animate` leaves
(`_MethodAnimation`) on one mobject, whether they share one target object, whether their builder calls differ,
and where they stand; and the Succession or lagged members after the first that are `_MethodAnimation`s.
python3 -I leaves_summary.py LEAVES.jsonl CENSUS.jsonl"""
import json, sys, collections as C
census = {}
for l in open(sys.argv[2]):
    d = json.loads(l)
    if d["t"] == "scene":
        census[(d["video"], d["unit"], d["scene"])] = d["plays"]
scenes, plays, mods, units = {}, [], [], []
key = lambda d: (d["video"], d["unit"], d["scene"])
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene": scenes[key(d)] = d
    elif d["t"] == "play": plays.append(d)
    elif d["t"] == "module": mods.append(d)
    elif d["t"] == "unit": units.append(d)
diff = {k for k, s in scenes.items() if k in census and census[k] != s["plays"]}
ok = {k for k in scenes if k not in diff}
P = print
P("# leaves pass, under the release's skipping play")
P(f"population: {len(units)} units, {len({u['video'] for u in units})} videos, {len(scenes)} scenes; import failures "
  f"{sum(1 for m in mods if 'error' in m)}; scenes raised {sum(1 for s in scenes.values() if s['error'])}; units exiting "
  f"with status 1 {sum(1 for u in units if u.get('code') == 1)}")
P(f"play-count check against the census: {len(diff)} scenes differ and are left out "
  f"(their plays with an .animate leaf: {sum(1 for p in plays if key(p) in diff)})")
PL = [p for p in plays if key(p) in ok]
P(f"counted: {len(ok)} scenes, {sum(scenes[k]['plays'] for k in ok)} plays; plays with an .animate leaf {len(PL)}")


def where(ls):
    """Succession, lagged (lag_ratio > 0 in another group), group (lag 0), or top."""
    g = {(l["group"], l["lag"]) for l in ls}
    if any(x == "Succession" for x, _ in g): return "Succession"
    if any(x and lag and lag > 0 for x, lag in g): return "lagged"
    if any(x for x, _ in g): return "group, lag 0"
    return "top level of the play"


def figure(name, rows, n=8):
    sc = {key(p) for p, _ in rows}
    P(f"  {name}: {len(rows)} plays, {len(sc)} scenes, {len({k[:2] for k in sc})} files, {len({k[0] for k in sc})} videos")
    return sc


multi, same_target, sep_target = [], [], []
for p in PL:
    ma = [l for l in p["leaves"] if l["cls"] == "_MethodAnimation"]
    by = C.defaultdict(list)
    for l in ma:
        by[l["mob"]].append(l)
    groups = [ls for ls in by.values() if len(ls) >= 2]
    if not groups:
        continue
    multi.append((p, groups))
    sh = [ls for ls in groups if len({l["target"] for l in ls}) < len(ls)]
    if sh:
        same_target.append((p, sh))
    if any(len({l["target"] for l in ls}) > 1 for ls in groups):
        sep_target.append((p, groups))
P("\n## plays with two or more .animate leaves on one mobject")
figure("all", multi)
figure("of those, two or more holding one target object (the shared target)", same_target)
figure("of those, two or more holding separate targets (built where written)", sep_target)
diffm = [(p, sh) for p, sh in same_target if any(len({json.dumps(l["methods"]) for l in ls}) > 1 for ls in sh)]
samem = [(p, sh) for p, sh in same_target if all(len({json.dumps(l["methods"]) for l in ls}) == 1 for ls in sh)]
figure("shared target, builder calls differ", diffm)
figure("shared target, every builder call the same", samem)
INCREMENTAL = {"shift", "scale", "rotate", "stretch", "flip", "rotate_about_origin", "increment_value", "apply_matrix",
               "apply_function", "apply_complex_function"}
P("    of those, with an incremental verb (shift, scale, rotate, ...: a repeat would have added, the shared target "
  "applies it once): " + str(sum(1 for p, sh in samem if any(m[0] in INCREMENTAL
                                                             for ls in sh for l in ls for m in l["methods"]))))
P("  shared target by where the pair stands: " + str(dict(C.Counter(where([l for ls in sh for l in ls]) for p, sh in same_target))))
P("  shared target and calls differ, by where: " + str(dict(C.Counter(where([l for ls in sh for l in ls]) for p, sh in diffm))))
P("  shared target and calls differ, by the calls: " + str(dict(C.Counter(
    " / ".join(sorted({"+".join(m[0] for m in l["methods"]) for l in ls})) for p, sh in diffm for ls in sh).most_common(12))))
for p, sh in diffm[:12]:
    ls = sh[0]
    P(f"   e.g. {p['video']}/source/{p['line']} {p['scene']} (play {p['play']}, {where(ls)}): "
      + "; ".join("+".join(m[0] for m in l["methods"]) for l in ls))
P("\n## Succession or lagged members after the first that are .animate leaves (any object)")
late = []
for p in PL:
    ls = [l for l in p["leaves"] if l["cls"] == "_MethodAnimation" and l["index"] and l["group"]
          and (l["group"] == "Succession" or (l["lag"] or 0) > 0)]
    if ls:
        late.append((p, ls))
figure("plays", late)
P(f"  leaves: {sum(len(ls) for _, ls in late)}; in a Succession {sum(1 for _, ls in late for l in ls if l['group'] == 'Succession')}, "
  f"lagged {sum(1 for _, ls in late for l in ls if l['group'] != 'Succession')}")
for p, ls in late[:6]:
    P(f"   e.g. {p['video']}/source/{p['line']} {p['scene']} (play {p['play']}): {len(ls)} members, {ls[0]['group']} lag {ls[0]['lag']}")
