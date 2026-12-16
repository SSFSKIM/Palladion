"""Per-frame drawn order of recorded scene-list cases (scenelist.json, owners_manim.json): the pinned Manim's
(release, via generate.play_case at 30 fps) and a head's SDK on the solved and windows routes. Scratch for the
stage-C 21-case check; not committed."""
import copy, json, os, sys

def load_cases(tests_dir, names):
    out = {}
    for f in ("scenelist_gen/scenelist.json", "scenelist_gen/owners_manim.json"):
        for c in json.load(open(os.path.join(tests_dir, f)))["cases"]:
            if c["name"] in names:
                out[c["name"]] = c
    return out

def release(case):
    import numpy as np
    import manim as M
    import generate as G
    from manim.utils.family import extract_mobject_family_members
    from manim.utils.iterables import list_update
    M.config.frame_rate = 30
    rows, plays, st = [], [], {}

    def paints(m):
        fill = getattr(m, "fill_rgbas", None); stroke = getattr(m, "stroke_rgbas", None)
        f = fill is not None and len(fill) and float(np.max(fill[:, 3])) > 0
        s_ = stroke is not None and len(stroke) and float(np.max(stroke[:, 3])) > 0 and float(getattr(m, "stroke_width", 0) or 0) > 0
        return bool(f or s_)
    orender, oplay = M.Scene.render, M.Scene.play

    def render(self, *a, **k):
        fn = type(self).construct
        cl = dict(zip(fn.__code__.co_freevars, (c.cell_contents for c in fn.__closure__)))
        name = cl["name"]
        r = self.renderer; oaf = r.add_frame

        def add_frame(frame, num_frames=1):
            fam = extract_mobject_family_members(list_update(self.mobjects, self.foreground_mobjects),
                                                 use_z_index=r.camera.use_z_index, only_those_with_points=True)
            within = {}

            def walk(m, anc):
                n = name(m)
                if n.endswith("'"):
                    anc = (n, [id(q) for q in m.family_members_with_points()])
                elif n == "?" and anc is not None and id(m) in anc[1]:
                    within[id(m)] = f"{anc[0]}.{anc[1].index(id(m))}"
                for q in m.submobjects:
                    walk(q, anc)
            for m in list_update(self.mobjects, self.foreground_mobjects):
                walk(m, None)

            def nm(m):
                return within.get(id(m)) or name(m)
            d = [nm(m) for m in fam]; s = [nm(m) for m in fam if paints(m)]
            rows.extend([(d, s)] * num_frames)
            return oaf(frame, num_frames)
        r.add_frame = add_frame
        return orender(self, *a, **k)

    def play(self, *a, **k):
        f0 = len(rows); out = oplay(self, *a, **k); plays.append([f0, len(rows)]); return out
    M.Scene.render, M.Scene.play = render, play
    try:
        G.play_case(copy.deepcopy(case))
        status = "ok"
    except Exception as e:  # noqa: BLE001
        status = f"{type(e).__name__}: {e}"
    finally:
        M.Scene.render, M.Scene.play = orender, oplay
    return {"status": status, "frames": len(rows), "plays": plays, "drawn": [d for d, _ in rows], "shown": [s for _, s in rows]}

MORPHS = ("ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes")


def scene_of(case):
    """listdiff.scene_of with each morph keyed by its label (`key='<label>'`), so its nodes are named."""
    import re
    from palladion.timeline.tests.test_owners import Script
    text = Script(case).source()[0]
    out = []
    for line in text.splitlines():
        m = re.match(r"i_(\w+) = (\w+)\((.*)\)$", line)
        if m and m.group(2) in MORPHS and not os.environ.get("NOKEY"):
            line = f"i_{m.group(1)} = {m.group(2)}({m.group(3)}, key={m.group(1)!r})"
        out.append(line)
    ns: dict = {}
    exec(compile("\n".join(out) + "\n", f"<{case['name']}>", "exec"), ns)  # noqa: S102
    for n in case["leaves"]:
        ns[n].node.key = n
    return ns["s"]


def sdk(case, route):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import adapter as AD
    from palladion.timeline import compile as C, solve as SV
    from palladion.timeline.tests import listdiff as LD
    from palladion.timeline.tests.wiremodel import Model
    real = SV.tool
    if route == "windows":
        SV.tool = lambda: None
    got = {}
    made = []
    rinit = C.Compiler.__init__

    def init(self, *a, **k):
        made.append(self)
        return rinit(self, *a, **k)
    C.Compiler.__init__ = init
    rcs = C.Compiler.check_solve

    def cs(self, wire):
        got["c"] = self
        return rcs(self, wire)
    C.Compiler.check_solve = cs
    try:
        s = scene_of(case)
        wire, label = AD.compile_scene(s)
    except Exception as e:  # noqa: BLE001
        return {"status": f"refused {type(e).__name__}: {str(e)[:300]}"}
    finally:
        SV.tool = real; C.Compiler.check_solve = rcs; C.Compiler.__init__ = rinit
    last = made[-1] if made else None
    out = {"status": "ok", "route": getattr(got.get("c"), "order_route", None), "label": label,
           "compilers": len(made), "arm": str(getattr(last, "arm", None)),
           "model_drew": bool(last is not None and last.__dict__.get("_model_drew"))}
    rej = AD.build(wire)
    if rej:
        return {**out, "status": "rejected: " + rej.get("stderr", str(rej))[:300]}
    model = Model(wire)
    read = LD.Read(model, AD._spans(wire, model, {"fps": 30}))
    end = read.end()
    t = model.comp.Timing(); r = t.Intervals(t.Root())
    out.update(frames=end, children=[list(read.spans[r.Children(j)]) for j in range(r.ChildrenLength())],
               drawn=[[k for k in read.drawn(f)] for f in range(end)],
               shown=[[k for k in AD._shown(read, f)] for f in range(end)])
    return out

if __name__ == "__main__":
    mode, tests_dir, listf, outf = sys.argv[1:5]
    names = sorted({l.split()[0] for l in open(listf) if l.strip()})
    cases = load_cases(tests_dir, set(names))
    res = {"missing": [n for n in names if n not in cases]}
    if mode == "release":
        sys.path.insert(0, os.path.join(tests_dir, "scenelist_gen"))
        res.update({n: release(cases[n]) for n in names if n in cases})
    else:
        head, pld = sys.argv[5:7]
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import adapter as AD
        AD.setup(head, pld)
        res.update({n: {rt: sdk(cases[n], rt) for rt in ("solved", "windows")} for n in names if n in cases})
    json.dump(res, open(outf, "w"))
    print("wrote", outf, len(res) - 1, "cases; missing", res["missing"])
