"""Which version of an animated value each updater read gets, in the pinned release's full loop (V10's census for V5's
closed table of read versions, 2026-12-12). Run by drive.py (mode `reads`) under the pinned release's venv (Manim CE
0.20.1), on the owner's reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository), each
unit in the owner-set driver's sandbox.

    python -I reads.py WORK MEDIA MODULE OUT full [SCENE ...]

Every frame at 30 fps through the release's loop, the raster stubbed (steps3.py's `full` mode).

Value events, marked on every member of the written object's family (an animation's `mobject`), with the frame, the
scene item (play counter), the leaf's top-level index in its play, the leaf's identity and class:
- `construct`: an animation's constructor changed its first argument's family (fingerprints before and after);
- `begin`, `interpolate` (a leaf's own interpolate, not inside its begin or finish), `finish`, `clean_up`
  (`clean_up_from_scene`), for leaf animations (a group's calls reach its leaves);
- `updater`: an updater call changed a member of its own object's family (fingerprints before and after);
- `body`: found at a read, when the member's fingerprint differs from the one taken at its last event (a write the
  instrument does not mark, by the scene's body between plays or by anything else).
Fingerprint: the member's points, fill and stroke rgbas and stroke width, as bytes, hashed.

Reads: the outermost call, during an updater call, of a wrapped getter on a mobject (get_critical_point and so every
get_center/get_x/get_top/..., length_over_dim and so width and height, get_start, get_end, point_from_proportion,
get_fill_opacity, get_stroke_opacity, get_fill_color, get_stroke_color, get_color, get_fill_rgbas, get_stroke_rgbas,
get_all_points, get_value, get_angle, get_length, get_start_and_end, get_vertices). NOT SEEN: a read of `.points` or
another attribute directly, a getter not in that list, and a read of a value through numpy on an array taken earlier.
Each read is attributed to the call's phase (O a scene updater on a frame, C a copy's call, F a finish's resume, A the
after-loop call, B a body call, E a wait's entry, N a play's first frame, Z frame 0) and to the read object's last
event, and classified by V5's table (draft of 2026-12-12) and its refusal rules; one `reads` line per scene."""
import collections as C, hashlib, importlib.util, inspect, json, os, pathlib, socket, subprocess, sys

WORK, MEDIA, MODULE, OUT, MODE = sys.argv[1:6]
ONLY = set(sys.argv[6:])
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}


def _no_network(*a, **k):
    raise OSError("the instrument has no network")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network
_popen = subprocess.Popen


class Popen(_popen):
    def __init__(self, args, *a, **k):
        first = args if isinstance(args, str) else args[0]
        if pathlib.Path(str(first).split()[0]).name not in TEX_PROGRAMS:
            raise OSError("the instrument starts no program but TeX")
        super().__init__(args, *a, **k)


subprocess.Popen = Popen
os.system = os.popen = lambda *a, **k: (_ for _ in ()).throw(OSError("the instrument starts no program"))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
assert manim.__version__ == "0.20.1"
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402

out = open(OUT, "a")
MANIM_DIR = os.path.dirname(os.path.realpath(manim.__file__)) + os.sep
S = {}


def reset(name):
    S.clear()
    S.update(name=name, frame=0, item=-1, inplay=False, play_first=None, ev={}, aev={}, fp={}, pobj={}, top={}, adv=set(),
             call=None, depth=0, inphase=set(), counts=C.Counter(), pending=[], since_frame=[], reads=0, calls=0, refused=0,
             errors=C.Counter())


def fingerprint(x):
    try:
        d = x.__dict__
        parts = [d.get(p) for p in ("points", "fill_rgbas", "stroke_rgbas")]
        h = hash(tuple(p.tobytes() if isinstance(p, np.ndarray) else None for p in parts))
        return (h, d.get("stroke_width"))
    except Exception:  # noqa: BLE001
        return None


def family(m):
    return m.get_family() if isinstance(m, manim.Mobject) else []


def mark(kind, a, members):
    rec = (kind, S["frame"], S["item"], S["top"].get(id(a), -1), id(a), type(a).__name__ if a is not None else None,
           bool(getattr(a, "remover", False)))
    for x in members:
        S["ev"][id(x)] = rec
        S["fp"][id(x)] = fingerprint(x)
        if a is not None:
            S["aev"][id(x)] = rec
    if kind == "begin":  # reads since the last frame write of an object this begin starts are reads before its begin
        ids = {id(x) for x in members}
        for r in S["since_frame"]:
            if r["oid"] in ids and not r.get("before_begin"):
                r["before_begin"] = True
                S["counts"][("5b tag", r["phase"], r["row"])] += 1


# ---- animation events (leaves only: a group's calls reach its leaves)
def is_leaf(a):
    return not (isinstance(a, manim.AnimationGroup) and getattr(a, "animations", None))


_init = Animation.__init__


def anim_init(self, *args, **kw):
    m = args[0] if args and isinstance(args[0], manim.Mobject) else kw.get("mobject")
    fam = family(m)
    before = [fingerprint(x) for x in fam]
    _init(self, *args, **kw)
    if fam and is_leaf(self):
        ch = [x for x, b in zip(fam, before) if fingerprint(x) != b]
        if ch:
            mark("construct", self, ch)


Animation.__init__ = anim_init


PHASES = (("begin", "begin"), ("finish", "finish"), ("clean_up_from_scene", "clean_up"))


def wrap_phase(cls, name, kind):
    """The outermost of a leaf's phase call (the base's or a subclass override) sets the context its interpolate calls
    mark under; a clean-up also marks the members it changed (fingerprints before and after), not the whole family."""
    orig = vars(cls)[name]

    def w(self, *a, **k):
        key = (id(self), name)
        if not is_leaf(self) or key in S["inphase"]:
            return orig(self, *a, **k)
        S["inphase"].add(key)
        prev = S.get("ctx")
        S["ctx"] = kind
        fam = family(getattr(self, "mobject", None)) if kind == "clean_up" else []
        before = [fingerprint(x) for x in fam]
        try:
            return orig(self, *a, **k)
        finally:
            S["ctx"] = prev
            S["inphase"].discard(key)
            ch = [x for x, b in zip(fam, before) if fingerprint(x) != b]
            if ch:
                mark(kind, self, ch)
    setattr(cls, name, w)


for _cls in [Animation] + [c for c in vars(manim).values()
                           if isinstance(c, type) and issubclass(c, Animation) and c is not Animation]:
    for _n, _k in PHASES:
        if _n in vars(_cls):
            wrap_phase(_cls, _n, _k)
_interp = Animation.interpolate


def interpolate(self, alpha):
    """A leaf's interpolate marks its event at once: `interpolate` on a frame, or `begin`/`finish`/`clean_up` when it
    runs inside that phase (begin's interpolate(0), finish's interpolate(1) before its resume calls the updaters,
    a fade's restore in its clean-up)."""
    r = _interp(self, alpha)
    if is_leaf(self) and not S.get("marking"):
        S["marking"] = True
        try:
            mark(S.get("ctx") or "interpolate", self, family(getattr(self, "mobject", None)))
        finally:
            S["marking"] = False
    return r


Animation.interpolate = interpolate
# subclasses with their own interpolate: marked the same way (a super() call into the base marks once more, harmlessly)
for _cls in [c for c in vars(manim).values() if isinstance(c, type) and issubclass(c, Animation) and c is not Animation]:
    if "interpolate" in vars(_cls):
        _o = vars(_cls)["interpolate"]

        def _wi(self, alpha, __o=_o):
            r = __o(self, alpha)
            if is_leaf(self) and not S.get("marking"):
                S["marking"] = True
                try:
                    mark(S.get("ctx") or "interpolate", self, family(getattr(self, "mobject", None)))
                finally:
                    S["marking"] = False
            return r
        _cls.interpolate = _wi


# ---- the call: phase and role, the copy calls that advance an animation's copies
PLACES = ("update_to_time", "begin", "compile_animation_data", "finish", "clean_up_from_scene", "play_internal")
BODY = ("resume_updating", "add_updater")


def where(_):
    place = body = None
    anim = fin = None
    f = sys._getframe(2)
    while f is not None:
        if f.f_code.co_filename.startswith(MANIM_DIR):
            name = f.f_code.co_name
            if anim is None and name == "update_mobjects" and isinstance(f.f_locals.get("self"), Animation):
                anim = f.f_locals["self"]
            if place is None and name in PLACES:
                place = name
            if fin is None and name == "finish" and isinstance(f.f_locals.get("self"), Animation):
                fin = f.f_locals["self"]
            if body is None and name in BODY:
                body = name
        f = f.f_back
    return place or body or "other", anim, fin


def phase_of(place, anim):
    if anim is not None:
        return "C"
    if place == "update_to_time":
        if S["frame"] == 0:
            return "Z"
        return "N" if S["frame"] == S["play_first"] else "O"
    return {"finish": "F", "play_internal": "A", "compile_animation_data": "E", "resume_updating": "B",
            "add_updater": "B", "begin": "begin", "clean_up_from_scene": "clean_up"}.get(place, "other")


def traced(fam, invoke):
    """One updater call: its phase, the reads it makes, the members of its own family it changes (an `updater` event),
    and a write it makes outside that family to an object another call read earlier this frame (rule 2)."""
    place, anim, fin = where(None)
    ph = phase_of(place, anim)
    before = [fingerprint(x) for x in fam]
    S["call"] = call = {"phase": ph, "anim": anim, "own": {id(x) for x in fam},
                        "top": S["top"].get(id(anim if anim is not None else fin), -1), "seen": set()}
    S["calls"] += 1
    try:
        invoke()
    finally:
        S["call"] = None
    ch = [x for x, b in zip(fam, before) if fingerprint(x) != b]
    if ch and anim is not None:
        S["adv"].add(id(anim))  # this animation's copies are advanced by updaters (a call changed a copy)
    chid = {id(x) for x in ch}
    for oid, (obj, readers) in S["pobj"].items():
        if oid not in chid and readers - {id(call)} and fingerprint(obj) != S["fp"].get(oid):
            ch.append(obj)
            chid.add(oid)
    if ch:
        for r in S["pending"]:  # rule 2: an earlier read this frame of a value this updater now overwrites
            if r["oid"] in chid and r["row"] == "1" and not r.get("rule2") and r["call"] is not call:
                r["rule2"] = True
                S["refused"] += 1  # the read keeps its row count; rule 2 refuses it on top
                S["counts"][("rule 2", r["phase"])] += 1
                S["counts"][("rule 2 overrides row", r["row"])] += 1
        mark("updater", None, ch)


def update(self, dt=0, recursive=True):
    if not self.updating_suspended:
        for updater in self.updaters:
            timed = "dt" in inspect.signature(updater).parameters
            if S.get("call") is None:
                traced(self.get_family(), (lambda: updater(self, dt)) if timed else (lambda: updater(self)))
            elif timed:
                updater(self, dt)
            else:
                updater(self)
    if recursive:
        for submob in self.submobjects:
            submob.update(dt, recursive=recursive)
    return self


def update_self(self, dt):
    """The scene's own updaters (Scene.add_updater), last on each frame: traced like a mobject's, with no own family."""
    for func in self.updaters:
        if S.get("call") is None:
            traced([], lambda: func(dt))
        else:
            func(dt)


manim.Scene.update_self = update_self
manim.Mobject.update = update


# ---- reads
def classify(call, x):
    oid = id(x)
    e = S["ev"].get(oid)
    ph = call["phase"]
    if e is None:
        return "static", None
    a = S["aev"].get(oid)
    if a is not None and a[4] in S["adv"] and a[2] == S["item"]:
        return "rule 4", a  # this item's animation of the object has copies an updater advances
    kind, fr, it, top, aid, cls, remover = e
    if fingerprint(x) != S["fp"].get(oid):
        return "7", e  # body (an unmarked write)
    if kind == "updater":
        return "rule 6 (updater-written, working value)", e
    if kind == "construct":
        return "6", e
    if kind == "clean_up":
        return "4", e
    if kind == "finish":
        return ("rule 3" if remover else "3"), e
    if kind == "begin":
        return "5", e
    if kind == "interpolate":
        if fr == S["frame"]:
            return "1", e
        if fr == S["frame"] - 1:
            return "2", e
        return "interpolate older than k-1", e
    return "other", e


def relation(call, e):
    if e is None:
        return "-"
    kind, fr, it, top, aid, cls, remover = e
    if kind in ("updater",):
        return "updater"
    if it != S["item"] or not S["inplay"]:
        return "ended" if it < S["item"] or not S["inplay"] else "?"
    if call["top"] < 0:
        return "scene"
    return "own" if top == call["top"] else ("earlier" if top < call["top"] else "later")


REFUSED = {"4", "6", "rule 2", "rule 3", "rule 4", "interpolate older than k-1", "other"}


RANK = {"7": 1, "2": 2, "5": 3, "3": 4, "1": 5}


def worst(call, members):
    """The read object's family: the member whose version is worst (a refused row first, then 7, 2, 5, 3, 1)."""
    best = ("static", None, None)
    for m in members:
        row, e = classify(call, m)
        if row == "static":
            continue
        if row in REFUSED:
            return row, e, m
        if best[0] == "static" or RANK.get(row, 9) < RANK.get(best[0], 9):
            best = (row, e, m)
    return best


def note_read(call, x, members):
    try:
        row, e, m = worst(call, members)
        if row == "static":
            if ("static", id(x)) not in call["seen"]:
                call["seen"].add(("static", id(x)))
                S["counts"][("static read", call["phase"])] += 1
                S["since_frame"].append({"oid": id(x), "row": "static", "phase": call["phase"], "call": call})
            return
        key = (id(x), row)
        if key in call["seen"]:  # one read per (call, object, row): an updater that reads a value often reads it once
            return
        call["seen"].add(key)
        rel = relation(call, e)
        own = "own key" if id(x) in call["own"] else "other key"
        S["reads"] += 1
        S["counts"][("row", row, call["phase"], rel, own)] += 1
        if row in REFUSED:
            S["refused"] += 1
        r = {"oid": id(m), "obj": m, "row": row, "phase": call["phase"], "call": call}
        S["pending"].append(r)
        S["since_frame"].append(r)
        if row == "1":
            S["pobj"].setdefault(id(m), (m, set()))[1].add(id(call))
    except Exception as ex:  # noqa: BLE001
        S["errors"][type(ex).__name__] += 1


def read_hook(name, orig):
    def w(self, *a, **k):
        call = S.get("call")
        if call is None or S["depth"]:
            return orig(self, *a, **k)
        S["depth"] += 1
        try:
            return orig(self, *a, **k)
        finally:
            try:
                note_read(call, self, self.get_family())
            finally:
                S["depth"] -= 1
    return w


GETTERS = {manim.Mobject: ("get_critical_point", "get_coord", "get_points_defining_boundary", "length_over_dim",
                           "get_start", "get_end", "point_from_proportion", "get_all_points", "get_start_and_end",
                           "get_color", "get_boundary_point", "get_center"),
           manim.VMobject: ("get_fill_opacity", "get_stroke_opacity", "get_fill_color", "get_stroke_color",
                            "get_fill_rgbas", "get_stroke_rgbas", "get_color", "get_start", "get_end",
                            "point_from_proportion", "get_start_and_end", "get_points_defining_boundary",
                            "get_anchors", "get_arc_length", "get_nth_curve_points"),
           manim.ValueTracker: ("get_value",), manim.Line: ("get_angle", "get_length", "get_start", "get_end"),
           manim.Polygram: ("get_vertices",)}
for _cls, _names in GETTERS.items():
    for _n in _names:
        if _n in vars(_cls):
            setattr(_cls, _n, read_hook(_n, vars(_cls)[_n]))


def _points_get(self):
    """`.points` read directly during an updater call, outside a wrapped getter: a read of this member alone."""
    v = self.__dict__["points"]
    if S.get("call") is not None and not S["depth"]:
        S["depth"] += 1
        try:
            note_read(S["call"], self, [self])
        finally:
            S["depth"] -= 1
    return v


def _points_set(self, v):
    self.__dict__["points"] = v


manim.Mobject.points = property(_points_get, _points_set)


# ---- plays, frames
def tops(anims):
    out_ = {}

    def walk(a, t):
        out_[id(a)] = t
        for c in getattr(a, "animations", None) or ():
            walk(c, t)
    for i, a in enumerate(anims):
        walk(a, i)
    return out_


_play = manim.Scene.play


def play(self, *a, **k):
    S["item"] += 1
    S["inplay"] = True
    S["play_first"] = S["frame"]
    S["adv"] = set()
    try:
        return _play(self, *a, **k)
    finally:
        S["inplay"] = False
        S["pending"] = []
        S["pobj"] = {}


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    S["top"] = tops(self.animations or [])
    return _begin(self)


manim.Scene.begin_animations = begin_animations


def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate
    S["frame"] += 1
    S["pending"] = []
    S["pobj"] = {}
    S["since_frame"] = []


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    n = int(duration / dt)
    self.time += n * dt
    S["frame"] += n
    S["pending"] = []
    S["pobj"] = {}
    S["since_frame"] = []


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


def emit_scene(err):
    cnt = {" | ".join(map(str, k)): v for k, v in S["counts"].items()}
    out.write(json.dumps({"t": "reads", "scene": S["name"], "error": err, "frames": S["frame"], "plays": S["item"] + 1,
                          "calls": S["calls"], "reads": S["reads"], "refused": S["refused"], "counts": cnt,
                          "errors": dict(S["errors"])}) + "\n")
    out.flush()


reset("<module>")
os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]
settle()
np.random.seed(0)
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
try:
    spec.loader.exec_module(module)
except BaseException as e:
    out.write(json.dumps({"t": "module", "error": type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]}) + "\n")
    sys.exit(0)
scenes = [c for c in vars(module).values() if isinstance(c, type) and issubclass(c, manim.Scene)
          and c.__module__ == module_path.stem and "construct" in vars(c)]
if ONLY:
    scenes = [c for c in scenes if c.__name__ in ONLY]
out.write(json.dumps({"t": "module", "scenes": len(scenes)}) + "\n"); out.flush()
for cls in scenes:
    settle()
    np.random.seed(0)
    reset(cls.__name__)
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    emit_scene(err)
