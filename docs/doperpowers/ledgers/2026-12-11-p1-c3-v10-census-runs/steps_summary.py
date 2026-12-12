"""The steps pass (full loop): per scene, the author updaters whose kept state changes (a step), and the figures the
design asks for, per population group (V5's core, the stratified sample, the control).
python3 -I steps_summary.py STEPS.jsonl UNTRACEABLE.json POPULATION.json"""
import json, sys, collections as C
U = json.load(open(sys.argv[2]))["records"]
POP = json.load(open(sys.argv[3]))
untraceable = {(r["video"], r["unit"], r["scene"]): {u["key"] for u in r["updaters"]} for r in U}
groups = {g: {(v, u, s[0]) for v, u, s in POP[g]} for g in ("core", "sample", "control")}
key = lambda d: (d["video"], d["unit"], d["scene"])
scenes, ups, units = {}, C.defaultdict(list), []
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene": scenes[key(d)] = d
    elif d["t"] == "updater": ups[key(d)].append(d)
    elif d["t"] == "unit": units.append(d)
P = print
EXT = ("animation", "updater", "body")


def ukey(u):
    return f"{u['qualname']}@{u['line']}"


def step(u):
    return u["author"] and any(a["frames_changed"] for a in u["state"].values())


def writer_key(w):
    return w.split(" on ")[0].replace(" @ ", "@")


def report(name, keys):
    P(f"\n# {name}: {len(keys)} scenes asked; ran {sum(1 for k in keys if k in scenes)}, raised "
      f"{sum(1 for k in keys if k in scenes and scenes[k]['error'])}, not reached {sum(1 for k in keys if k not in scenes)}")
    ran = [k for k in keys if k in scenes and not scenes[k]["error"]]
    steps = {k: [u for u in ups[k] if step(u)] for k in ran}
    steps = {k: v for k, v in steps.items() if v}
    named = sum(1 for k in ran if untraceable.get(k) and any(ukey(u) in untraceable[k] for u in ups[k]))
    P(f"scenes with an author updater: {sum(1 for k in ran if any(u['author'] for u in ups[k]))}; with a step: {len(steps)}; "
      f"with an updater V5's file names, found by key: {named}")
    P("state kinds that change, by step: " + str(dict(C.Counter(a["kind"] for v in steps.values() for u in v
                                                                for a in u["state"].values() if a["frames_changed"]))))

    def fig(title, pick, show=True):
        rows = [(k, u) for k, v in steps.items() for u in v if pick(k, u)]
        sc = {k for k, _ in rows}
        P(f"\n## {title}: {len(sc)} of {len(steps)} scenes with a step, {len({k[:2] for k in sc})} files, "
          f"{len({k[0] for k in sc})} videos ({len({(k, ukey(u)) for k, u in rows})} steps)")
        if show:
            seen = set()
            for k, u in sorted(rows, key=lambda r: r[0]):
                if (k, ukey(u)) in seen:
                    continue
                seen.add((k, ukey(u)))
                P(f"   e.g. {k[0]}/source/{u['line']} {k[2]}: {u['qualname']}")
                if len(seen) == 3:
                    break
        return rows
    fig("a step reads a value something else changes while it is attached",
        lambda k, u: any(u["external_by"].get(b) for b in EXT))
    for b in EXT:
        fig(f"  of which by {b}", lambda k, u, b=b: u["external_by"].get(b), False)
    fig("a step whose reads never change", lambda k, u: not any(u["external_by"].get(b) for b in EXT))
    fig("the scene's body edits the step's helper between plays", lambda k, u: u["body_edits"])
    fig("a step makes or removes mobjects", lambda k, u: u["structural"])

    def writers(k, u, rel=None, kind=None):
        out_ = []
        for w in u["writers"]:
            who, r = w.rsplit(" | ", 1)
            wk = writer_key(who)
            if rel and r != rel:
                continue
            k2 = "own" if wk == ukey(u) else "another untraceable step" if wk in untraceable.get(k, set()) else "another updater"
            if kind is None or k2 == kind:
                out_.append(w)
        return out_
    fig("a step reads what another updater wrote, changed between its calls", lambda k, u: writers(k, u))
    fig("  the writer another untraceable step of the scene (V5's keys)",
        lambda k, u: writers(k, u, kind="another untraceable step"))
    fig("  the writer a traceable updater", lambda k, u: writers(k, u, kind="another updater"), False)
    fig("a step's read follows another step's write through something not a direct property (holds the written object)",
        lambda k, u: writers(k, u, rel="holds the written object", kind="another untraceable step"))
    fig("a property a step writes is also written by an animation", lambda k, u: u["shared_with_animation"])
    fig("  and the step reads that object", lambda k, u: any("step reads this object" in x for x in u["shared_with_animation"]), False)
    P("   by animation class: " + str(dict(C.Counter(x.split(" | ")[1] for v in steps.values() for u in v
                                                      for x in u["shared_with_animation"]).most_common(8))))
    fig("a step stepped on a play's copy, with state through its argument or bound self",
        lambda k, u: u["copy_state"].get("argument or bound self"))
    P("   by the play's class: " + str(dict(C.Counter(c for v in steps.values() for u in v
                                                      if u["copy_state"].get("argument or bound self")
                                                      for c in u["copy_calls"]).most_common(8))))
    att = sum(u["frames_attached"] for v in steps.values() for u in v)
    idle = sum(u["frames_idle"] for v in steps.values() for u in v)
    P(f"\n## idle stepped object-frames (drawn state equal to the previous frame's, attached): {idle} of {att} "
      f"({100 * idle / max(att, 1):.1f}%)")
    per = sorted(100 * sum(u["frames_idle"] for u in v) / sum(u["frames_attached"] for u in v)
                 for v in steps.values() if sum(u["frames_attached"] for u in v))
    if per:
        q = lambda f: per[min(len(per) - 1, int(f * len(per)))]
        P(f"   by scene, % idle: min {per[0]:.1f}, p25 {q(0.25):.1f}, median {q(0.5):.1f}, p75 {q(0.75):.1f}, "
          f"max {per[-1]:.1f}; at 0% {sum(1 for x in per if x == 0)}, at 100% {sum(1 for x in per if x == 100)}")


P(f"population: {len(units)} units, {len({u['video'] for u in units})} videos; units late "
  f"{sum(1 for u in units if u.get('late'))}, exiting 1 {sum(1 for u in units if u.get('code') == 1)}")
for g in ("core", "sample", "control"):
    report(g, sorted(groups[g]))
