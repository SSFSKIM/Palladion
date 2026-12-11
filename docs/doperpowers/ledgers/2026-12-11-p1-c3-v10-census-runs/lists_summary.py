"""(c), under the release's skipping play: later list edits through member lists a Transform's alignment
changed. python3 -I lists_summary.py LISTS.jsonl CENSUS.jsonl [MAC72.jsonl PICK_MAC.json]"""
import json, sys, collections as C
census = {}
for path in sys.argv[2:3] + sys.argv[3:4]:
    for l in open(path):
        d = json.loads(l)
        if d["t"] == "scene":
            census[(d["video"], d["unit"], d["scene"])] = d["plays"]
scenes, hits, aligned, mods, units = {}, [], [], [], []
for l in open(sys.argv[1]):
    d = json.loads(l)
    k = (d.get("video"), d.get("unit"), d.get("scene"))
    if d["t"] == "scene": scenes[k] = d
    elif d["t"] == "hit": hits.append(d)
    elif d["t"] == "aligned": aligned.append(d)
    elif d["t"] == "module": mods.append(d)
    elif d["t"] == "unit": units.append(d)
diff = sorted(k for k, s in scenes.items() if k in census and census[k] != s["plays"])
missing = sorted(k for k in scenes if k not in census)
ok = {k for k in scenes if k not in diff}
P = print
P("# (c), under the release's skipping play")
P(f"population: {len(units)} files (all unique files that define a construct; chosen by syntax only in that), "
  f"{len(scenes)} scenes; failed to import {sum(1 for m in mods if 'error' in m)} {C.Counter(m['error'].split(':')[0] for m in mods if 'error' in m)}; "
  f"scenes raised {sum(1 for s in scenes.values() if s['error'])} {C.Counter(s['error'].split(':')[0] for s in scenes.values() if s['error'])}")
P(f"play-count check against the census (full loop): {len(diff)} scenes differ and are left out; {len(missing)} scenes not in the census")
for k in diff[:40]:
    P("   differs:", k, "census", census[k], "skip", scenes[k]["plays"])
plays = sum(scenes[k]["plays"] for k in ok)
P(f"counted: {len(ok)} scenes, {plays} plays")
tb = C.Counter()
for k in ok:
    for key, n in (scenes[k].get("transform_begins") or {}).items():
        tb[key] += n
P("\n## denominator: Transform begins (isinstance of the release's Transform), by class and whether the family changed")
bycls = C.defaultdict(C.Counter)
for key, n in tb.items():
    cls, where, ch = key.split("|")
    bycls[cls][(where, ch)] += n
for cls, c in sorted(bycls.items(), key=lambda x: -sum(x[1].values())):
    P(f"  {cls}: {sum(c.values())} begins; changed {c[('stays','changed')]} (stays) + {c[('replaced','changed')]} (replaced); "
      f"unchanged {c[('stays','unchanged')]} + {c[('replaced','unchanged')]}")
tot = sum(tb.values()); chg = sum(n for k, n in tb.items() if k.endswith("|changed"))
P(f"  all: {tot} begins, {chg} changed a family "
  f"(stays {sum(n for k, n in tb.items() if '|stays|changed' in k)}, replaced {sum(n for k, n in tb.items() if '|replaced|changed' in k)})")
al = [a for a in aligned if (a["video"], a["unit"], a["scene"]) in ok]
P(f"  of the changed: padding copies gained in {sum(1 for a in al if a['gained'])}, a member pushed under a new group in {sum(1 for a in al if a['pushed'])}")
H = [h for h in hits if (h["video"], h["unit"], h["scene"]) in ok]
def fig(name, hs):
    sc = {(h["video"], h["unit"], h["scene"]) for h in hs}
    P(f"\n## {name}: {len(hs)} edits, {len(sc)} scenes, {len({s[:2] for s in sc})} files")
    P("   by kind:", dict(C.Counter(h["kind"] for h in hs)), " by the transform's class:", dict(C.Counter(h["first_cls"] for h in hs)))
    P("   parent list changed by the alignment itself:", sum(1 for h in hs if h.get("parent_list_changed")))
    for h in hs[:12]:
        P(f"   e.g. {h['video']}/source/{h['line']} {h['scene']}: {h['kind']} of a {h['x']} (play {h['play']}, {h['by'] or 'between plays'}) "
          f"through {h['first_cls']} at {h['first_line']} (play {h['first_play']})")
    return sc
narrow = fig("narrow: a later Scene.replace of a strict member of a family an earlier alignment changed",
             [h for h in H if h["kind"] == "replace"])
fig("wide: every later list edit through such a family", H)
json.dump(sorted(narrow), open("narrow-scenes.json", "w"))
