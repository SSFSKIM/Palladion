"""The redraw closures of a scene (V10 for C3 and V5, 2026-12-13): every `always_redraw` closure and every author's
`become` inside an updater, measured over the frames of the pinned release's own loop (Manim CE 0.20.1, 30 fps, the
raster stubbed), one `redraw` line per scene. Run by drive-reads.py (mode `redraw`) in the owner-set driver's
sandbox, on the owner's reference set in place (never copied into the repository).

    python -I redraw.py WORK MEDIA MODULE OUT full [SCENE ...]

A closure is an `always_redraw` call (keyed by the call's site in the scene's source) or an updater that calls
`become` (keyed by the updater function's source line). Per closure, over the frames it ran:
- calls, frames; the output's members with points per call (distinct counts), its per-member style (fill and
  stroke rgbas, stroke width; distinct hashes), its anchors (points rows / 4, summed over members; per frame, the
  frame's last call), its distinct outputs (calls whose geometry and style hashes repeat are one), its strings
  (Text, MarkupText, Tex, MathTex, SingleStringMathTex, DecimalNumber and Integer at the top of the output's tree;
  distinct tuples);
- its recipe: the classes constructed outermost while the closure's updater ran (counts per call, summed);
- whether another updater call read a member of the redrawn object (a wrapped getter), and which animations of a
  play had a member of it in their family.
Shown only, per instance (third run, 2026-12-13): calls are all calls, and the recipe is summed over them. A
closure's site can redraw several objects (a helper attached to many, an always_redraw in a loop): each object it
writes is an instance, and every other measure is taken per instance once per rendered frame, from the frame's last
call on that instance, when the instance is in the scene's family as the frame renders. Members, style and strings
change when they change within an instance; outputs and strings are summed over instances; a frame's anchors are
summed over its shown instances. A call on an animation's copy, or a second call on an instance in the same frame,
adds to calls and to `outputs_all_calls` only.
Form: (b) text whose string changes; (a) members and style constant, and the recipe one recognised shape
constructor (SHAPES); (a-text) a text whose string never changes, only placed (members and style constant); (c)
anything else, with its reason."""
import collections as C, hashlib, importlib.util, json, os, pathlib, socket, subprocess, sys

WORK, MEDIA, MODULE, OUT, MODE = sys.argv[1:6]
WORK_DIRS = tuple({os.path.abspath(WORK) + os.sep, os.path.realpath(WORK) + os.sep})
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
import manim.animation.updaters.mobject_update_utils as MUU  # noqa: E402

out = open(OUT, "a")
S = {}
SHAPES = ("Line", "DashedLine", "Arrow", "Vector", "DoubleArrow", "Dot", "Circle", "Arc", "Rectangle", "Square",
          "Polygon", "Brace", "ParametricFunction", "TangentLine", "Elbow", "Angle", "RightAngle", "Ellipse",
          "Annulus", "Sector", "AnnularSector", "Triangle", "RoundedRectangle", "CurvedArrow", "DashedVMobject")
TEXTC = ("Text", "MarkupText", "Paragraph", "Tex", "MathTex", "SingleStringMathTex", "DecimalNumber", "Integer",
         "Variable")


def reset(name):
    S.clear()
    S.update(name=name, frame=0, call=None, closures={}, upd2cid={}, rfam={}, ctor_depth=0, ctors=None,
             errors=C.Counter(), pending={}, scene=None)


def site(depth):
    f = sys._getframe(depth)
    while f is not None:
        fn = f.f_code.co_filename
        if fn.startswith(WORK_DIRS) and not fn.endswith("redraw.py"):
            return f"{os.path.relpath(fn, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


def new_closure(cid, kind, where):
    S["closures"].setdefault(cid, {"kind": kind, "site": where, "calls": 0, "members": C.Counter(),
                                   "styles": set(), "outputs": set(), "strings": set(), "recipe": C.Counter(),
                                   "anchors_by_frame": {}, "frames": set(), "read_by": C.Counter(),
                                   "animated_by": C.Counter(), "classes": C.Counter(),
                                   "outputs_all_calls": set(), "inst": {}})
    return S["closures"][cid]


# ---- always_redraw: the release's own lines, with the closure tagged
def always_redraw(func):
    cid = "always_redraw @ " + site(2)
    new_closure(cid, "always_redraw", cid.split(" @ ")[1])
    mob = func()

    def upd(_):
        return mob.become(func())
    S["upd2cid"][id(upd)] = cid
    mob.add_updater(upd)
    for m in mob.get_family():
        S["rfam"][id(m)] = cid
    return mob


MUU.always_redraw = always_redraw
manim.always_redraw = always_redraw


# ---- the updater call context
def _key_of(updater):
    cid = S["upd2cid"].get(id(updater))
    if cid is not None:
        return cid
    code = getattr(updater, "__code__", None)
    if code is None:
        return None
    fn = code.co_filename
    rel = os.path.relpath(fn, WORK) if fn.startswith(WORK_DIRS) else os.path.basename(fn)
    return f"updater @ {rel}:{code.co_firstlineno}"


def run_updater(owner, updater, invoke):
    prev = S["call"]
    S["call"] = {"owner": id(owner), "key": _key_of(updater), "ctors": C.Counter()}
    S["ctor_depth"] = 0
    try:
        return invoke()
    finally:
        S["call"] = prev


def update(self, dt=0, recursive=True):
    if not self.updating_suspended:
        for updater in self.updaters:
            timed = "dt" in __import__("inspect").signature(updater).parameters
            if S["call"] is None:
                run_updater(self, updater, (lambda: updater(self, dt)) if timed else (lambda: updater(self)))
            elif timed:
                updater(self, dt)
            else:
                updater(self)
    if recursive:
        for submob in self.submobjects:
            submob.update(dt, recursive=recursive)
    return self


manim.Mobject.update = update
_scene_update_self = manim.Scene.update_self


def update_self(self, dt):
    for func in self.updaters:
        if S["call"] is None:
            run_updater(self, func, lambda: func(dt))
        else:
            func(dt)


manim.Scene.update_self = update_self

# ---- constructors inside an updater call: the outermost ones are the closure's recipe
_minit = manim.Mobject.__init__


def mob_init(self, *a, **k):
    call = S.get("call")
    if call is None:
        return _minit(self, *a, **k)
    outer = S["ctor_depth"] == 0
    S["ctor_depth"] += 1
    try:
        return _minit(self, *a, **k)
    finally:
        S["ctor_depth"] -= 1
        if outer:
            call["ctors"][type(self).__name__] += 1


manim.Mobject.__init__ = mob_init


def _wrap_inits():
    """A subclass whose __init__ does work before super().__init__ still counts once: the depth is taken at the
    outermost subclass __init__ (wrapped here for every Mobject class the release exports)."""
    for cls in [c for c in vars(manim).values() if isinstance(c, type) and issubclass(c, manim.Mobject)]:
        if "__init__" in vars(cls) and cls is not manim.Mobject:
            orig = vars(cls)["__init__"]

            def w(self, *a, __o=orig, **k):
                call = S.get("call")
                if call is None:
                    return __o(self, *a, **k)
                outer = S["ctor_depth"] == 0
                S["ctor_depth"] += 1
                try:
                    return __o(self, *a, **k)
                finally:
                    S["ctor_depth"] -= 1
                    if outer:
                        call["ctors"][type(self).__name__] += 1
            w.__wrapped__ = orig
            cls.__init__ = w


_wrap_inits()
manim.Mobject.__init__ = mob_init


# ---- the output's measures
def _h(*parts):
    h = hashlib.blake2b(digest_size=12)
    for p in parts:
        if isinstance(p, np.ndarray):
            h.update(str(p.shape).encode())
            h.update(np.ascontiguousarray(p).tobytes())
        else:
            h.update(repr(p).encode())
    return h.hexdigest()


def strings_of(m):
    """The strings at the top of the output's tree: a text-bearing member is taken whole, not descended into."""
    names = {c.__name__ for c in type(m).__mro__}
    if names & set(TEXTC):
        s = getattr(m, "tex_string", None) or getattr(m, "text", None) or getattr(m, "original_text", None)
        if s is None and hasattr(m, "number"):
            s = f"number {m.number!r}"
        return [f"{type(m).__name__}: {s}"]
    outl = []
    for sm in m.submobjects:
        outl += strings_of(sm)
    return outl


def measure(cl, mob, call):
    """Measure a call's output; the call counts now, its measures when the frame renders (flush)."""
    fam = mob.get_family()
    withp = [m for m in fam if len(getattr(m, "points", ())) > 0]
    anchors = sum(len(m.points) // 4 for m in withp)
    style = _h(*[(type(m).__name__, getattr(m, "fill_rgbas", None), getattr(m, "stroke_rgbas", None),
                  getattr(m, "stroke_width", None)) for m in withp])
    geom = _h(*[np.asarray(m.points) for m in withp])
    strs = tuple(strings_of(mob))
    cl["calls"] += 1
    cl["recipe"].update(call["ctors"])
    cl["outputs_all_calls"].add((geom, style, strs))
    return {"members": len(withp), "style": style, "output": (geom, style, strs), "strs": strs,
            "class": type(mob).__name__, "anchors": anchors}


def flush():
    """A frame renders: per closure, the last call whose target is in the scene's family is the frame's output."""
    if not S["pending"]:
        return
    sc = S["scene"]
    shown = {id(m) for m in sc.get_mobject_family_members()} if sc is not None else set()
    for cid, by_target in S["pending"].items():
        cl = S["closures"][cid]
        anchors = None
        for tid, meas in by_target.items():  # one entry per target: the frame's last call on it
            if tid not in shown:
                continue
            inst = cl["inst"].setdefault(tid, {"members": set(), "styles": set(), "outputs": set(), "strings": set(),
                                               "frames": 0})
            inst["members"].add(meas["members"])
            inst["styles"].add(meas["style"])
            inst["outputs"].add(meas["output"])
            inst["strings"].add(meas["strs"])
            inst["frames"] += 1
            cl["members"][meas["members"]] += 1
            cl["classes"][meas["class"]] += 1
            anchors = (anchors or 0) + meas["anchors"]
        if anchors is not None:
            cl["anchors_by_frame"][S["frame"]] = anchors
            cl["frames"].add(S["frame"])
    S["pending"].clear()


_become = manim.Mobject.become


def become(self, mobject, *a, **k):
    call = S.get("call")
    if call is not None and call["key"] is not None:
        cl = S["closures"].get(call["key"]) or new_closure(call["key"], "become in an updater", call["key"].split(" @ ")[1])
        try:
            meas = measure(cl, mobject, call)
            by_target = S["pending"].setdefault(call["key"], {})
            by_target.pop(id(self), None)
            by_target[id(self)] = meas
        except Exception as ex:  # noqa: BLE001
            S["errors"]["measure " + type(ex).__name__] += 1
        r = _become(self, mobject, *a, **k)
        for m in self.get_family():
            S["rfam"][id(m)] = call["key"]
        return r
    return _become(self, mobject, *a, **k)


manim.Mobject.become = become


# ---- who else reads or animates a redrawn object
def read_hook(orig):
    def w(self, *a, **k):
        call = S.get("call")
        if call is not None:
            cid = S["rfam"].get(id(self))
            if cid is not None and cid != call["key"] and cid in S["closures"]:
                S["closures"][cid]["read_by"][call["key"] or "?"] += 1
        return orig(self, *a, **k)
    return w


for _n in ("get_critical_point", "get_center", "get_x", "get_y", "get_top", "get_bottom", "get_left", "get_right",
           "get_start", "get_end", "point_from_proportion", "length_over_dim", "get_color", "get_fill_color",
           "get_stroke_color", "get_fill_opacity", "get_all_points", "get_corner", "get_boundary_point"):
    for _cls in (manim.Mobject, manim.VMobject):
        if _n in vars(_cls):
            setattr(_cls, _n, read_hook(vars(_cls)[_n]))

_play = manim.Scene.play


def play(self, *anims, **kw):
    S["scene"] = self
    for a in anims:
        stack = [a]
        while stack:
            x = stack.pop()
            if isinstance(x, manim.AnimationGroup):
                stack += list(getattr(x, "animations", []))
                continue
            mob = getattr(x, "mobject", None)
            if isinstance(mob, manim.Mobject):
                hit = {S["rfam"][id(m)] for m in mob.get_family() if id(m) in S["rfam"]}
                for cid in hit:
                    if cid in S["closures"]:
                        S["closures"][cid]["animated_by"][type(x).__name__] += 1
    return _play(self, *anims, **kw)


manim.Scene.play = play


# ---- frames: the raster stubbed
def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate
    S["frame"] += 1
    S["scene"] = scene
    flush()


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    n = int(duration / dt)
    self.time += n * dt
    S["frame"] += 1
    flush()
    S["frame"] += n - 1


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


def form_of(cl):
    insts = list(cl["inst"].values())
    strs = {s for i in insts for s in i["strings"] if s}
    members_const = all(len(i["members"]) == 1 for i in insts)
    style_const = all(len(i["styles"]) == 1 for i in insts)
    if any(len({s for s in i["strings"] if s}) > 1 for i in insts):
        return "b", "a string that changes"
    rec = cl["recipe"]
    per_call = {k: v / max(cl["calls"], 1) for k, v in rec.items()}
    outer = [k for k, v in per_call.items() if v >= 1 - 1e-9]
    if strs and members_const and style_const:
        return "a-text", "a text whose string never changes, placed by what it reads"
    if not members_const:
        return "c", "its members with points change"
    if not style_const:
        return "c", "its style changes"
    if len(outer) == 1 and sum(per_call.values()) <= 1 + 1e-9 and outer[0] in SHAPES:
        return "a", outer[0]
    return "c", "recipe " + (", ".join(f"{k} x{v:g}" for k, v in sorted(per_call.items())) or "none")


def pct(xs, q):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(q * (len(xs) - 1) + 0.5))] if xs else None


def emit_scene(err):
    cls_out = []
    for cid, cl in S["closures"].items():
        a = list(cl["anchors_by_frame"].values())
        form, why = form_of(cl) if cl["inst"] else (("never shown", "") if cl["calls"] else ("never called", ""))
        insts = list(cl["inst"].values())
        allstr = {s for i in insts for s in i["strings"]}
        cls_out.append({"closure": cid, "kind": cl["kind"], "form": form, "why": why, "calls": cl["calls"],
                        "frames_called": len(cl["frames"]), "members": dict(cl["members"]),
                        "instances": len(insts), "instance_frames": sum(i["frames"] for i in insts),
                        "styles": max((len(i["styles"]) for i in insts), default=0),
                        "outputs": sum(len(i["outputs"]) for i in insts),
                        "outputs_all_calls": len(cl["outputs_all_calls"]),
                        "strings": sum(len(i["strings"]) for i in insts),
                        "string_examples": [list(s) for s in list(allstr)[:3]],
                        "anchors": {"median": pct(a, 0.5), "p90": pct(a, 0.9), "max": max(a) if a else None},
                        "recipe": dict(cl["recipe"]), "classes": dict(cl["classes"]),
                        "read_by": dict(cl["read_by"]), "animated_by": dict(cl["animated_by"])})
    out.write(json.dumps({"t": "redraw", "scene": S["name"], "error": err, "frames": S["frame"],
                          "closures": cls_out, "errors": dict(S["errors"])}) + "\n")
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
