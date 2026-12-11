"""Objects that carry a live updater after being the subject of a non-replacing Transform (V10's census, 2026-12-11).
python3 -I morph.py RUN2.jsonl MAC72.jsonl PICK_MAC.json"""
import json, sys, collections as C
pick = {(v, u, s[0]) for v, u, s in json.load(open(sys.argv[3]))}
rows, scenes, files = [], set(), set()
for path, mac in ((sys.argv[1], False), (sys.argv[2], True)):
    for line in open(path):
        d = json.loads(line)
        key = (d.get("video"), d.get("unit"), d.get("scene"))
        if not mac and key in pick:  # those scenes are the macOS run's (Linux fonts end them early)
            continue
        if d["t"] == "morphed":
            rows.append(d)
        elif d["t"] == "scene":
            scenes.add(key)
        elif d["t"] == "unit" and not mac:
            files.add(key[:2])
print(f"population: {len(files)} files, {len(scenes)} scenes")
PROPER = ("Transform", "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform")
GROUPS = {"Transform proper (Transform, TransformFromCopy, Clockwise-, CounterclockwiseTransform)": PROPER,
          "MoveToTarget": ("MoveToTarget",), ".animate": ("_MethodAnimation",)}
for name, classes in GROUPS.items():
    objs = []
    for d in rows:
        firsts = [s for s in d["subj"] if s[0] in classes]
        if not firsts:
            continue
        p = min(s[1] for s in firsts)
        after = {int(k): v for k, v in d["byplay"].items() if int(k) >= p}
        frames = sum(v["frames"] for v in after.values())
        if not frames:
            continue
        kinds = C.Counter()
        for v in after.values():
            for k, n in v.items():
                if k not in ("frames", "none"):
                    kinds[k] += n
        dt = any(q >= p for q in d["dtplays"])
        objs.append((d, firsts[0], frames, kinds, dt))
    sc = {(d["video"], d["unit"], d["scene"]) for d, *_ in objs}
    print(f"\n## {name}: {len(objs)} objects carry a live updater at a frame after it, in {len(sc)} scenes, {len({s[:2] for s in sc})} files")
    print("   by class of the first such animation:", dict(C.Counter(f[0] for _, f, *_ in objs)))
    print("   dt updater after it:", sum(1 for *_, dt in objs if dt))
    cat = C.Counter()
    for d, f, fr, kinds, dt in objs:
        k = set(kinds)
        if "structure" in k:
            c = "structure (become / rebuilt)"
        elif "rotation-or-scale-or-shape" in k:
            c = "rotation, scale or shape" + (" + colour/opacity" if "colour-or-opacity" in k else "") + (" + position" if "position" in k else "")
        elif "position" in k:
            c = "position alone" + (" + colour/opacity" if "colour-or-opacity" in k else "")
        elif "colour-or-opacity" in k:
            c = "colour or opacity alone"
        else:
            c = "nothing changed"
        cat[(c, "dt" if dt else "no dt")] += 1
    for (c, dt), n in sorted(cat.items(), key=lambda x: -x[1]):
        print(f"   {n:5d}  {c}  [{dt}]")
    for d, f, fr, kinds, dt in sorted(objs, key=lambda o: -sum(o[3].values()))[:6]:
        print(f'   e.g. {d["video"]}/source/{f[2]} {d["scene"]} {f[0]} -> {d["mob"]}; live frames after {fr}; changes {dict(kinds)}; dt={dt}; {d["updaters"][:2]}')
