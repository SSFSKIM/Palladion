"""One-frame records (C3 V10, for V3's solve page): what the pinned Manim CE 0.20.1 does on the frame where one
animation's alpha reaches 1 and, in the same frame, another animation begins or is set up.

Each scene runs through a real `Scene` at 30 fps with the raster stubbed (dry run; `CairoRenderer.render`,
`update_frame` and `save_static_frame_data` replaced), one scene per process:

    env -i HOME="$HOME" PATH=<TinyTeX bin>:/usr/bin:/bin PYTHONHASHSEED=0 <pinned venv>/bin/python -P -s -B \
        oneframe.py KEY OUT.jsonl        # appends one JSON line; `oneframe.py --list` prints the keys

`PYTHONHASHSEED=0` because a `TransformMatchingShapes` matches through `hash()` keys iterated as a set (the
scene-list generator's rule); `-I` would ignore it, so the run is isolated by `env -i`, `-P` and `-s`.

The line of one scene:

- `events`: in call order, every `_setup_scene`, `begin`, `interpolate` (with its `alpha`), `finish` and
  `clean_up_from_scene` call of every animation in the scene, top level and nested; every `Scene.add`, `remove`,
  `replace`, `add_foreground_mobjects` and `remove_foreground_mobjects` call; and every `Mobject.update` call on a
  mobject that holds updaters and is not suspended (`updater`). Each event has `frame` (the frame it falls before:
  an event at frame k happens after frame k - 1 is drawn and before frame k is drawn, so a play's closing `finish`
  and `clean_up_from_scene` carry the next play's first frame) and `parent` (the index of the event whose call
  made it, or null). A subclass's override calling `super()` is one event: a call is logged once per animation and
  method on the call stack.
- `plays`: per `Scene.play`, its first frame, its frame count and its top-level animations.
- `frames`: frames k - 1, k and k + 1 (k is `shared`), each read as the frame is drawn (after its interpolate and
  updaters): `t` (the scene's time in the play), `mobjects` and `foreground_mobjects` as [label, [family labels]],
  and `objects`: per object the scene or its animations name, the 15 writers-golden `columns`.
- `shared`: k, how it was found (`rule`), and the frames of the two events that meet there.

Labels: the scene's names (minimal scenes: this file's; corpus: `generate.py`'s `play_case`, which names the case's
objects and the groups Manim makes for its animations). An object neither names is labelled with Manim's own name
for it (`Mobject.name`, its class name) and its order of first sight in the record, `name@n`: so are a
`TransformMatchingShapes`' pieces in the minimal scenes. Animations are labelled by the scene; a member of a labelled
group that the scene does not label is `parent[i]`, and a group animation's `Group` (also a
`TransformMatchingShapes`') takes its animation's label, and a `FadeTransform`'s group and its copy of the target take
the label and the label + "'", as `generate.py` names them.

The corpus cases are `corpus_cases.json` (the seven cases as main's `scenelist.json` and `owners_manim.json` hold
them), replayed through `generate.py`'s `play_case`, found in `scenelist_gen/` beside this file or at its place in
the repository.
"""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path

import manim as M
import numpy as np
from manim.animation.animation import Animation
from manim.renderer.cairo_renderer import CairoRenderer

HERE = Path(__file__).resolve().parent
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]
FPS = 30
ST: dict = {}


def reset():
    ST.clear()
    ST.update(frame=0, events=[], stack=[], frames=[], plays=[], anims={}, names={}, made={}, scene=None,
              case_names=None, case_held=None, corpus=False)


reset()


# ---- labels
def find_case():
    """generate.py's play_case on the call stack: its names (read from its frame, once)."""
    if ST["case_names"] is None and ST["corpus"]:
        f = sys._getframe(1)
        while f is not None and f.f_code.co_name != "play_case":
            f = f.f_back
        if f is not None:
            ST["case_names"], ST["case_held"] = f.f_locals["names"], f.f_locals["held"]


def lab(m) -> str:
    find_case()
    hit = ST["names"].get(id(m))
    if hit is not None and hit[0] is m:
        return hit[1]
    if ST["case_names"] is not None:
        label = ST["case_names"].get(id(m))
        if label is not None and ST["case_held"].get(id(m)) is m:
            return label
    hit = ST["made"].get(id(m))
    if hit is not None and hit[0] is m:
        return hit[1]
    label = f"{getattr(m, 'name', type(m).__name__)}@{len(ST['made'])}"
    ST["made"][id(m)] = (m, label)  # held, so no later object takes its id
    return label


def name_mob(label, m):
    ST["names"][id(m)] = (m, label)
    return m


def anim_label(a):
    hit = ST["anims"].get(id(a))
    return hit[1] if hit is not None and hit[0] is a else None


def named_anywhere(m):
    hit = ST["names"].get(id(m))
    if hit is not None and hit[0] is m:
        return True
    return ST["case_names"] is not None and ST["case_held"].get(id(m)) is m


def label_anim(a, label):
    """Labels `a` and, recursively, its members the scene left unlabelled as label[i]. A group animation's group
    (Manim's `Group` of its members' mobjects) takes the animation's label, as generate.py names it."""
    if anim_label(a) is None:
        ST["anims"][id(a)] = (a, label)
    group = getattr(a, "group", None)
    if isinstance(group, M.Mobject) and not named_anywhere(group) and id(group) not in ST["made"]:
        name_mob(anim_label(a), group)
    for i, sub in enumerate(getattr(a, "animations", None) or ()):
        label_anim(sub, f"{anim_label(a)}[{i}]")


# ---- the log
def log(ev):
    ev = {"i": len(ST["events"]), "frame": ST["frame"], **ev,
          "parent": ST["stack"][-1][2] if ST["stack"] else None}
    ST["events"].append(ev)
    return ev["i"]


def all_subclasses(cls):
    out, todo = [], [cls]
    while todo:
        c = todo.pop()
        out.append(c)
        todo.extend(c.__subclasses__())
    return out


METHODS = ("_setup_scene", "begin", "interpolate", "finish", "clean_up_from_scene")


def wrap_anim(orig, name):
    def w(self, *a, **k):
        if any(s[0] == id(self) and s[1] == name for s in ST["stack"]):  # a super() call of a logged call
            return orig(self, *a, **k)
        label = anim_label(self)
        if label is None:  # an animation a scene's animation made for itself (none is expected)
            label = f"{type(self).__name__}@anim{len(ST['anims'])}"
            ST["anims"][id(self)] = (self, label)
        ev = {"anim": label, "call": name}
        if name == "interpolate":
            ev["alpha"] = float(a[0] if a else k["alpha"])
        i = log(ev)
        ST["stack"].append((id(self), name, i))
        try:
            return orig(self, *a, **k)
        finally:
            ST["stack"].pop()
    w.__wrapped__ = orig
    return w


for cls in all_subclasses(Animation):
    for name in METHODS:
        if name in vars(cls):
            setattr(cls, name, wrap_anim(vars(cls)[name], name))


def wrap_scene(name):
    orig = getattr(M.Scene, name)

    def w(self, *mobs, **k):
        i = log({"call": "scene." + name, "mobs": [lab(m) for m in mobs]})
        ST["stack"].append((id(self), "scene." + name, i))
        try:
            return orig(self, *mobs, **k)
        finally:
            ST["stack"].pop()
    return w


for _n in ("add", "remove", "replace", "add_foreground_mobjects", "remove_foreground_mobjects"):
    setattr(M.Scene, _n, wrap_scene(_n))

_update = M.Mobject.update


def update(self, dt=0, recursive=True):
    if self.updaters and not self.updating_suspended:
        log({"call": "updater", "mob": lab(self), "updaters": len(self.updaters), "dt": float(dt)})
    return _update(self, dt, recursive)


M.Mobject.update = update


# ---- plays: labels from the caller, frame accounting
_play = M.Scene.play


def play(self, *anims, **k):
    ST["scene"] = self
    case_frame = sys._getframe(1)
    find_case()
    specs = case_frame.f_locals.get("arg") if ST["case_names"] is not None else None

    def by_spec(a, spec):
        ST["anims"].setdefault(id(a), (a, spec["label"]))
        for sub, s in zip(getattr(a, "animations", None) or (), spec.get("anims", ())):
            by_spec(sub, s)
    if specs is not None:
        for a, s in zip(anims, specs):
            by_spec(a, s)
    for i, a in enumerate(anims):
        label_anim(a, anim_label(a) or f"play{len(ST['plays'])}[{i}]")
    rec = {"play": len(ST["plays"]), "first_frame": ST["frame"], "anims": [anim_label(a) for a in anims]}
    ST["plays"].append(rec)
    i = log({"call": "scene.play", "play": rec["play"], "anims": rec["anims"]})
    ST["stack"].append((id(self), "scene.play", i))
    try:
        return _play(self, *anims, **k)
    finally:
        ST["stack"].pop()
        rec["frames"] = ST["frame"] - rec["first_frame"]


M.Scene.play = play


# ---- the stubbed raster: each frame read as it is drawn
def watched():
    out = {}
    for m, label in ST["names"].values():
        out[label] = m
    if ST["case_names"] is not None:
        for i, label in ST["case_names"].items():
            out.setdefault(label, ST["case_held"][i])
    for a, _ in list(ST["anims"].values()):
        for attr in ("mobject", "target_mobject"):
            m = getattr(a, attr, None)
            # a target with no points and no name is a placeholder (a Transform's empty Mobject before begin)
            if isinstance(m, M.Mobject) and (attr == "mobject" or named_anywhere(m) or
                                             m.family_members_with_points()):
                out.setdefault(lab(m), m)
    return out


def read(m, family):
    def num(f):
        try:
            return float(f())
        except Exception:  # noqa: BLE001  an object with no points has no centre or size
            return None
    c = None
    try:
        c = m.get_center() if m.has_points() or m.family_members_with_points() else None
    except Exception:  # noqa: BLE001
        pass
    drawn = next((f for f in m.get_family() if f.has_points()), None)
    if drawn is not None and hasattr(drawn, "get_fill_rgbas"):
        fill, stroke = drawn.get_fill_rgbas()[0], drawn.get_stroke_rgbas()[0]
        paint = [*map(float, fill), *map(float, stroke), float(drawn.get_stroke_width())]
    else:
        paint = [None] * 9
    geo = [None] * 5 if c is None else [float(c[0]), float(c[1]), float(c[2]), num(lambda: m.width),
                                        num(lambda: m.height)]
    return geo + paint + [1.0 if any(x is m for x in family) else 0.0]


def snapshot(scene, t, frozen=False):
    family = scene.get_mobject_family_members()
    ST["frames"].append({
        "frame": ST["frame"], "play": len(ST["plays"]) - 1, "play_frame": ST["frame"] - ST["plays"][-1]["first_frame"],
        "t": float(t), **({"frozen": True} if frozen else {}),
        "mobjects": [[lab(m), [lab(x) for x in m.get_family()]] for m in scene.mobjects],
        "foreground_mobjects": [[lab(m), [lab(x) for x in m.get_family()]] for m in scene.foreground_mobjects],
        "objects": {n: read(m, family) for n, m in sorted(watched().items())}})
    ST["frame"] += 1


def render(self, scene, time, moving_mobjects=None):
    snapshot(scene, time)


def freeze_current_frame(self, duration):
    """A static Wait's play: Manim writes int(duration * fps) copies of one frame; each is recorded."""
    for j in range(int(duration / (1 / self.camera.frame_rate))):
        snapshot(ST["scene"], j / self.camera.frame_rate, frozen=True)


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
M.Scene.add_sound = lambda self, *a, **k: None


# ---- the minimal scenes
LEFT, RIGHT, UP, DOWN = M.LEFT, M.RIGHT, M.UP, M.DOWN


def shape(label, cls, where):
    return name_mob(label, getattr(M, cls)().set_fill(opacity=0.5).move_to(where))


def setup_scene(c, same):
    """SET-UP: one play, AnimationGroup(Succession(A, B), C); A = FadeIn(a), B = FadeIn(b), each 1 s, so B is set
    up (Succession activates it) on frame 30, where C's 1 s run ends. C acts on b (same) or on c (other)."""
    def build(sc):
        a, b, o = shape("a", "Square", 3 * LEFT), shape("b", "Circle", ORIGIN), shape("c", "Triangle", 3 * RIGHT)
        m = b if same else o
        pre = []
        if c in ("fadeout", "indicate", "replacement"):
            pre.append(m)
        if pre:
            sc.add(*pre)
        if c == "fadein":
            C = M.FadeIn(m)
        elif c == "fadeout":
            C = M.FadeOut(m)
        elif c == "laggedstart":
            C = M.LaggedStart(name_anim("C.0", M.FadeIn(m)))
        elif c == "group":
            C = M.AnimationGroup(name_anim("C.0", M.FadeIn(m)))
        elif c == "indicate":
            C = M.Indicate(m)
        elif c == "replacement":
            C = M.ReplacementTransform(m, shape("t", "Star", 2 * UP))
        A, B = name_anim("A", M.FadeIn(a)), name_anim("B", M.FadeIn(b))
        succ = name_anim("S", M.Succession(A, B))
        top = name_anim("G", M.AnimationGroup(succ, name_anim("C", C)))
        sc.play(top)
    return build, {"rule": "setup", "setup": "B", "other": "C"}


def x_anim(x, same, y, z, w):
    m = y if same else z
    if x == "fadein":
        return M.FadeIn(m)
    if x == "fadeout":
        return M.FadeOut(m)
    if x == "indicate":
        return M.Indicate(m)
    if x == "replacement":
        return M.ReplacementTransform(m, shape("t", "Circle", 2 * UP))
    if x == "fromcopy":
        return M.TransformFromCopy(m, shape("t", "Circle", 2 * UP))
    if x == "fadetransform":
        return M.FadeTransform(m, shape("t", "Circle", 2 * UP))
    if x == "transform":
        tg = name_mob("t", M.VGroup(shape("t.sq", "Square", 2 * UP + LEFT), shape("t.tri", "Triangle", 2 * UP + RIGHT)))
        return M.TransformMatchingShapes(m, tg)
    if x == "group":
        if same:  # a Succession on y
            return M.Succession(name_anim("X.0", M.Indicate(y)), name_anim("X.1", M.FadeOut(y)))
        # an AnimationGroup holding a LaggedStart, on z and w
        return M.AnimationGroup(name_anim("X.0", M.LaggedStart(name_anim("X.0.0", M.FadeIn(z)),
                                                               name_anim("X.0.1", M.FadeIn(w)))))
    raise KeyError(x)


def begin_scene(form, x, same):
    """BEGIN: Y = FadeIn(y), 1 s; X begins on the frame where Y's alpha reaches 1 (frame 30). `group`: one play,
    AnimationGroup(Y, X, lag_ratio=1); `plays`: play(Y), then play(X). X acts on y (same) or on z (other)."""
    def build(sc):
        y, z, w = shape("y", "Square", 2 * LEFT), shape("z", "Triangle", 2 * RIGHT), shape("w", "Star", 2 * DOWN)
        if not same and x != "fadein":
            sc.add(z)  # what X acts on is on the scene, except for a FadeIn, which brings it on
        Y = name_anim("Y", M.FadeIn(y))
        X = name_anim("X", x_anim(x, same, y, z, w))
        if form == "group":
            sc.play(name_anim("G", M.AnimationGroup(Y, X, lag_ratio=1)))
        else:
            sc.play(Y)
            sc.play(X)
    rule = "alpha" if form == "group" else "begin"
    return build, {"rule": rule, "ends": "Y", "begins": "X"}


ORIGIN = M.ORIGIN


def name_anim(label, a):
    ST["anims"][id(a)] = (a, label)
    group = getattr(a, "group", None)
    if isinstance(group, M.Mobject) and not named_anywhere(group):
        name_mob(label, group)  # named when built, before any frame can see it
    if isinstance(a, M.FadeTransform):  # its Group(source, copy of target), named as generate.py names them
        name_mob(label, a.mobject)
        name_mob(label + "'", a.mobject[1])
    return a


def minimal():
    out = {}
    for c in ("fadein", "fadeout", "laggedstart", "group"):
        for v in ("same", "other"):
            out[f"set-up/{c}-{v}"] = setup_scene(c, v == "same")
    out["set-up/indicate-other"] = setup_scene("indicate", False)
    out["set-up/replacement-other"] = setup_scene("replacement", False)
    for form in ("group", "plays"):
        for x in ("fadein", "fadeout", "indicate", "replacement", "fromcopy", "fadetransform", "transform", "group"):
            for v in ("same", "other"):
                out[f"begin-{form}/{x}-{v}"] = begin_scene(form, x, v == "same")
    return out


# The 7 corpus cases: (file, the set-up animation's label, the other animation's label), from V3's table.
CORPUS = {"gen0362": ("scenelist.json", "a6", "a8"), "gen0398": ("scenelist.json", "a5", "a7"),
          "gen0562": ("scenelist.json", "a9", "a12"), "own0549": ("owners_manim.json", "a2", "a5"),
          "own0601": ("owners_manim.json", "a2", "a5"), "own0607": ("owners_manim.json", "a4", "a8"),
          "own0789": ("owners_manim.json", "a3", "a5")}


# ---- the shared frame
def first(events, pred):
    return next((e["frame"] for e in events if pred(e)), None)


def shared(events, rule):
    ev = events
    if rule["rule"] == "setup":  # the set-up animation's _setup_scene, and the other's first alpha >= 1
        k = first(ev, lambda e: e.get("anim") == rule["setup"] and e["call"] == "_setup_scene")
        end = first(ev, lambda e: e.get("anim") == rule["other"] and e["call"] == "interpolate" and e["alpha"] >= 1)
        return {"k": k, "rule": f"frame of {rule['setup']}'s _setup_scene",
                f"{rule['setup']} set up": k, f"{rule['other']} alpha reaches 1": end, "agree": k == end}
    end = first(ev, lambda e: e.get("anim") == rule["ends"] and e["call"] == "interpolate" and e["alpha"] >= 1)
    beg = first(ev, lambda e: e.get("anim") == rule["begins"] and e["call"] == "begin")
    moves = first(ev, lambda e: e.get("anim") == rule["begins"] and e["call"] == "interpolate" and e["alpha"] > 0)
    k = end
    return {"k": k, "rule": f"first frame with {rule['ends']}'s alpha >= 1", f"{rule['ends']} alpha reaches 1": end,
            f"{rule['begins']} begin": beg, f"{rule['begins']} first alpha > 0": moves}


def configure():
    M.config.dry_run = True
    M.config.disable_caching = True
    M.config.frame_rate = FPS
    M.config.pixel_width, M.config.pixel_height = 64, 36
    M.config.progress_bar = "none"
    M.config.verbosity = "ERROR"
    M.config.media_dir = str(HERE / "media")
    M.logger.setLevel("ERROR")


def run(key):
    reset()
    configure()
    if key.startswith("corpus/"):
        cid = key.split("/", 1)[1]
        fname, setup, other = CORPUS[cid]
        ST["corpus"] = True
        gen = next(d for d in (HERE / "scenelist_gen", HERE.parents[2] / "python/palladion/timeline/tests/scenelist_gen")
                   if (d / "generate.py").exists())
        sys.path.insert(0, str(gen))
        import generate  # noqa: PLC0415  generate.py's config lines run at import; ours are set after
        configure()
        case = json.loads((HERE / "corpus_cases.json").read_text())[cid]
        recorded_after = case.get("after")
        after = generate.play_case(case)
        rule = {"rule": "setup", "setup": setup, "other": other}
        extra = {"case": cid, "source": fname, "generator": str(Path(generate.__file__).name),
                 "after_matches_record": after == recorded_after}
    else:
        build, rule = minimal()[key]

        class S(M.Scene):
            def construct(self):
                build(self)
        S().render()
        extra = {}
    sh = shared(ST["events"], rule)
    k = sh["k"]
    return {"key": key, "manim": M.__version__, "python": sys.version.split()[0],
            "hash_seed": os.environ.get("PYTHONHASHSEED"), "fps": FPS, **extra, "columns": COLUMNS, "shared": sh,
            "plays": ST["plays"], "events": ST["events"],
            "frames": [f for f in ST["frames"] if k is not None and abs(f["frame"] - k) <= 1]}


def main():
    if M.__version__ != "0.20.1":
        sys.exit(f"the records are of Manim CE 0.20.1, not {M.__version__}")
    if sys.argv[1] == "--list":
        print("\n".join([*minimal(), *(f"corpus/{c}" for c in CORPUS)]))
        return
    key, out = sys.argv[1], sys.argv[2]
    line = run(key)
    with open(out, "a") as f:
        f.write(json.dumps(line, separators=(",", ":")) + "\n")
    print(key, "k =", line["shared"]["k"], "events", len(line["events"]), "frames", len(line["frames"]))


if __name__ == "__main__":
    main()
