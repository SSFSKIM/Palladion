"""The ruling's classes over the census's full loop (V10's census, 2026-12-11): leaves with a live updater on a copy,
split into follows, steps and cancelled. python3 -I summ2.py MERGED.jsonl, where MERGED is the full loop's records
from palladion-cpu with the 72 scenes that Linux fonts stopped replaced by their macOS run's (`instrument.py`).
The Transform-subject count is morph.py's, over the narrowed rerun."""
import json, sys, collections as C
recs, plays, scenes, morph = [], {}, [], []
for line in open(sys.argv[1]):
    d = json.loads(line)
    t = d["t"]
    if t == "rec": recs.append(d)
    elif t == "play": plays[(d["video"], d["unit"], d["scene"], d["play"])] = d
    elif t == "scene": scenes.append(d)
    elif t == "morphed": morph.append(d)
pop = C.Counter()
for s in scenes:
    for k, n in (s.get("leaves") or {}).items():
        pop[k] += n
leaves = C.defaultdict(list)
for r in recs:
    leaves[(r["video"], r["unit"], r["scene"], r["play"], r["leaf"])].append(r)


def P(*a):
    print(*a)


def where(k, rs):
    return f'{k[0]}/source/{rs[0]["line"]} {k[2]} (play {k[3]}, leaf {k[4]})'


def rollup(name, items, n_ex=4):
    sc = {k[:3] for k, _ in items}
    P(f"\n## {name}: leaves {len(items)}, plays {len({k[:4] for k, _ in items})}, scenes {len(sc)}, files {len({k[:2] for k, _ in items})}")
    P("  by class:", dict(C.Counter(rs[0]["anim"] for _, rs in items).most_common(12)))
    P("  top-level / member:", dict(C.Counter("member" if rs[0]["group"] else "top" for _, rs in items)),
      " target made:", dict(C.Counter(rs[0]["target_when"] for _, rs in items)))
    P("  roles that changed:", dict(C.Counter(tuple(sorted(r["role"] for r in rs if r["changed"])) for _, rs in items).most_common(6)))
    fr = sorted(max(len(r["changed"]) for r in rs) for _, rs in items)
    if fr:
        P("  frames changed per leaf (max over roles): median", fr[len(fr) // 2], "p90", fr[int(len(fr) * .9)], "max", fr[-1])
    for k, rs in items[:n_ex]:
        P("   e.g.", where(k, rs), rs[0]["anim"], [(r["role"], len(r["changed"])) for r in rs], rs[0]["updaters"][:2])


follows_dt, follows, cancelled, startfirst, nochange = [], [], [], [], []
for k, rs in leaves.items():
    roles = {r["role"]: r for r in rs}
    if any(len(r["changed"]) >= 2 for r in rs):
        (follows_dt if any(r["dt"] for r in rs if len(r["changed"]) >= 2) else follows).append((k, rs))
    elif (t := roles.get("target_mobject")) and t["changed"] == [t["first_frame"]]:
        cancelled.append((k, rs))
    elif any(r["changed"] for r in rs):
        startfirst.append((k, rs))
    else:
        nochange.append((k, rs))
P("# Leaves with a live updater on a copy:", len(leaves), "in", len({k[:4] for k in leaves}), "plays,",
  len({k[:3] for k in leaves}), "scenes,", len({k[:2] for k in leaves}), "files")
rollup("follows (a copy changes at 2+ frames; no dt updater among the changing copies)", follows)
rollup("steps (a copy changes at 2+ frames; a dt updater on the changing copies)", follows_dt)
rollup("cancelled (the target changes at its first update only)", cancelled)
rollup("first update only, not the target (start copy catching up)", startfirst)
rollup("live, unchanged", nochange, 2)

# always_redraw on its own: its updater is `mob.become(func())` on the original, so on a copy it rewrites the animated object
red = [(k, rs) for k, rs in leaves.items() if any(r["redraw"] for r in rs)]
red_self = [(k, rs) for k, rs in red if any(r["side_self"] for r in rs)]
rollup("always_redraw on a copy (all)", red, 2)
rollup("always_redraw on a copy whose become rewrote the animated object itself", red_self, 3)
side = [(k, rs) for k, rs in leaves.items() if any(r["side"] for r in rs)]
rollup("a copy's updater changed other objects of the scene", side, 3)

# inside a group: the member's starting copy suspended, target live
grp = [(k, rs) for k, rs in leaves.items() if rs[0]["group"]]
grp_t = [(k, rs) for k, rs in grp if any(r["role"] in ("target_mobject", "target_copy") for r in rs) and rs[0]["start_suspended"]]
rollup("members of a group with a live copy (all)", grp, 2)
rollup("members whose starting copy is suspended while the target is live", grp_t, 3)
rollup("  ... and the target changed", [(k, rs) for k, rs in grp_t if any(r["changed"] for r in rs if r["role"].startswith("target"))], 4)

# step updaters: copies per frame
dtc = C.Counter()
for p in plays.values():
    for fn, n in (p.get("dt_copies_per_frame_max") or {}).items():
        dtc[n] += 1
P("\n## dt updaters on copies: plays x updater functions by the most copies that ran it in one frame:", dict(sorted(dtc.items())))
P("   (state kept outside the mobject is stepped that many times per frame)")

# .animate where it differs from ApplyMethod: a member of a group, on an object that carries an updater
am = {k: n for k, n in pop.items() if k.startswith("_MethodAnimation|")}
tot = sum(am.values())
P(f"\n## .animate leaves {tot}; members of a group {sum(n for k, n in am.items() if '|group|' in k)};"
  f" on an object with an updater {sum(n for k, n in am.items() if '|objupd|' in k)};"
  f" both {sum(n for k, n in am.items() if '|group|objupd|' in k)}")
am_g = [(k, rs) for k, rs in leaves.items() if rs[0]["anim"] == "_MethodAnimation" and rs[0]["group"]]
rollup(".animate members with a live copy", am_g, 4)
rollup("  ... whose copy changed", [(k, rs) for k, rs in am_g if any(r["changed"] for r in rs)], 6)
ap = {k: n for k, n in pop.items() if k.startswith("ApplyMethod|")}
P("  ApplyMethod leaves", sum(ap.values()), dict(ap))

# Population by animation class (no Wait)
cls = C.Counter()
for k, n in pop.items():
    cls[k.split("|")[0]] += n
P("\n## animation leaves by class (all plays):", dict(cls.most_common(25)))
P("   of which top-level/member:", dict(C.Counter({w: sum(n for k, n in pop.items() if f'|{w}|' in k and not k.startswith('Wait|')) for w in ('top', 'group')})))
