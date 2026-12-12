"""The remove pass, under the release's skipping play: `Scene.remove` calls whose subject is off the scene's lists
while members of its family are on them (the release removes nothing there; a remove of the whole family would),
and of those, the ones with such a member drawn. python3 -I removes_pass_summary.py REMOVES.jsonl CENSUS.jsonl"""
import json, sys, collections as C
census = {}
for l in open(sys.argv[2]):
    d = json.loads(l)
    if d["t"] == "scene":
        census[(d["video"], d["unit"], d["scene"])] = d["plays"]
scenes, rows, mods, units = {}, [], [], []
key = lambda d: (d["video"], d["unit"], d["scene"])
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene": scenes[key(d)] = d
    elif d["t"] == "remove": rows.append(d)
    elif d["t"] == "module": mods.append(d)
    elif d["t"] == "unit": units.append(d)
diff = {k for k, s in scenes.items() if k in census and census[k] != s["plays"]}
ok = {k for k in scenes if k not in diff}
P = print
P("# remove pass, under the release's skipping play")
P(f"population: {len(units)} units, {len({u['video'] for u in units})} videos, {len(scenes)} scenes; import failures "
  f"{sum(1 for m in mods if 'error' in m)}; scenes raised {sum(1 for s in scenes.values() if s['error'])}; units exiting "
  f"with status 1 {sum(1 for u in units if u.get('code') == 1)}")
P(f"play-count check against the census: {len(diff)} scenes differ and are left out (their remove subjects: "
  f"{sum(1 for r in rows if key(r) in diff)})")
R = [r for r in rows if key(r) in ok]
call = lambda r: (key(r), r["call"])
P(f"counted: {len(ok)} scenes; remove subjects {len(R)} in {len({call(r) for r in R})} calls "
  f"(between plays {sum(1 for r in R if not r['in_play'])}, inside a play {sum(1 for r in R if r['in_play'])})")


def fig(name, rs, n=3):
    sc = {key(r) for r in rs}
    P(f"\n## {name}: {len(rs)} subjects in {len({call(r) for r in rs})} calls, {len(sc)} scenes, "
      f"{len({k[:2] for k in sc})} files, {len({k[0] for k in sc})} videos")
    P("   by subject class: " + str(dict(C.Counter(r["cls"] for r in rs).most_common(6))))
    for (k, line), c in C.Counter((key(r), r["line"]) for r in rs).most_common(n):
        P(f"   e.g. {k[0]}/source/{line} {k[2]} ({c})")


B = [r for r in R if not r["in_play"]]
fig("between plays, subject an entry of the lists itself (removed whole)", [r for r in B if r["subject"] == "listed"], 0)
ins = [r for r in B if r["subject"] == "inside"]
fig("between plays, subject inside a listed entry, which the release splits", ins)
calls = {call(r): r for r in ins}
P(f"   the split calls gain {sum(r['entries_gained'] for r in calls.values())} entries in place of their holders, "
  f"{sum(r['gained_drawn'] for r in calls.values())} of them drawn; holders by class "
  + str(dict(C.Counter(r["holder"] for r in ins).most_common(6))))
off = [r for r in B if r["subject"] == "off"]
fig("between plays, subject off the lists and no family member on them (nothing to do)", [r for r in off if r["members_on"] == 0], 0)
part = [r for r in off if r["members_on"] > 0]
fig("between plays, subject off the lists while a family member is on them (the release removes nothing)", part)
fig("  of those, with such a member drawn (fill or stroke opacity above 0)", [r for r in part if r["members_on_drawn"] > 0])
I = [r for r in R if r["in_play"]]
P(f"\n## inside a play (removers' clean-up): {len(I)} subjects; listed {sum(1 for r in I if r['subject'] == 'listed')}, "
  f"inside {sum(1 for r in I if r['subject'] == 'inside')}, off with no family member on "
  f"{sum(1 for r in I if r['subject'] == 'off' and r['members_on'] == 0)}, off with a member on "
  f"{sum(1 for r in I if r['subject'] == 'off' and r['members_on'] > 0)}")
