"""What an updater's step keeps and reads, frame by frame, in the pinned release's full loop (V10's census,
2026-12-11, for the step run at build). Run by drive.py under the pinned release's venv (`tests/parity/README.md`:
Manim CE 0.20.1), on the owner's reference set at ~/.local/share/palladion-manim-ref/ (never copied into the
repository), each unit in the owner-set driver's sandbox (`tests/parity/registration/owner_set.py`).

    python -I steps.py WORK MEDIA MODULE OUT full [SCENE ...]

Every frame at 30 fps through `Scene.play_internal` and `update_to_time`, the raster stubbed and the renderer's
clock counting every frame. `Mobject.update` is the release's own loop with each updater call wrapped:
- state: every ndarray, number and list of numbers reachable from the updater (its closure, the module globals its
  code names, its defaults, a bound method's `__self__`, up to three levels into containers and author objects,
  and the author attributes of the mobjects among them), hashed before and after the call, each labelled by where it
  lives and by kind (`array`, `number`, `list`);
- reads: the mobjects whose attributes the call reads (`Mobject.__getattribute__` patched only for the call), and
  whether any of them changed between two calls of the updater by something else: an animation of the play, another
  updater, or the scene's body between plays;
- writes: the read mobjects whose points, colours, opacities or widths the call changed;
- whether the call adds or removes mobjects (`Scene.add/remove`, `Mobject.add/remove`);
- idle frames: on each frame the updater is called, whether the drawn state of its object's family and of every object
  it has written equals the previous frame's;
- a property it writes that an animation also writes (fingerprints of the animated families before the play's
  interpolate and before the scene's updaters, less what updaters wrote), with the animation's class;
- its calls on a play's copy (made while an animation's `update_mobjects` runs), with where the state it changed
  lives (argument or bound self, against closure or global).
One `updater` line per updater of a scene (aggregated over its calls), one `scene` line per scene."""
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
WORKP = os.path.realpath(WORK)
S = {}
PROPS = ("points", "fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas", "fill_color", "stroke_color",
         "fill_opacity", "stroke_opacity", "color")
BASE_ATTRS = set()
for _f in (manim.Mobject, manim.VMobject, manim.VGroup, manim.Dot, manim.ValueTracker, manim.Line, manim.Circle,
           manim.Square, manim.Arrow, manim.DecimalNumber):
    try:
        BASE_ATTRS |= set(vars(_f()))
    except Exception:
        pass
BASE_ATTRS |= {"target", "saved_state", "updaters", "points", "submobjects", "name"}


def reset(name):
    S.clear()
    S.update(name=name, play=-1, plays=0, frame=-1, inplay=False, seq=0, cur=None, ups={}, lastwrite={}, anim=set(),
             reading=None, structural=None, animwrites={}, oncopy=None, anims=[], pre=None, seq_at_frame=0)


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


def author(obj):
    mod = getattr(type(obj), "__module__", "") or ""
    m = sys.modules.get(mod)
    fn = getattr(m, "__file__", "") or ""
    return bool(fn) and os.path.realpath(fn).startswith(WORKP)


def leaf(v):
    """(kind, digest) for a value kept as state, or None."""
    if isinstance(v, np.ndarray):
        if v.dtype == object:
            return None
        return ("array", hashlib.blake2b(np.ascontiguousarray(v).tobytes() + str(v.shape).encode(), digest_size=8).hexdigest(),
                list(v.shape), str(v.dtype))
    if isinstance(v, (bool, int, float, np.integer, np.floating)) and not isinstance(v, type):
        return ("number", repr(float(v)), [], type(v).__name__)
    if isinstance(v, (list, tuple)) and v and len(v) <= 100000 and all(
            isinstance(x, (int, float, np.integer, np.floating)) and not isinstance(x, bool) for x in v):
        return ("list", hashlib.blake2b(repr([float(x) for x in v]).encode(), digest_size=8).hexdigest(), [len(v)], "list")
    return None


def roots(fn, mob):
    """(label, value) of everything the updater can reach directly."""
    out_ = []
    f = getattr(fn, "__func__", fn)
    code = getattr(f, "__code__", None)
    if getattr(fn, "__self__", None) is not None:
        out_.append(("self", fn.__self__))
    if code is not None:
        for name, cell in zip(code.co_freevars, getattr(f, "__closure__", None) or ()):
            try:
                out_.append((f"closure:{name}", cell.cell_contents))
            except ValueError:
                pass
        g = getattr(f, "__globals__", {})
        for name in code.co_names:
            if name in g and not isinstance(g[name], (type(sys), type)) and not callable(g[name]):
                out_.append((f"global:{name}", g[name]))
        for i, dv in enumerate(getattr(f, "__defaults__", None) or ()):
            out_.append((f"default:{i}", dv))
    out_.append(("arg", mob))
    return out_


def walk_state(fn, mob):
    """label -> (kind, digest, shape, dtype), and the mobjects reached (for writes)."""
    state, mobs, seen = {}, {}, set()

    def visit(label, v, depth):
        if id(v) in seen and not isinstance(v, (int, float, bool)):
            return
        if isinstance(v, manim.Scene):
            return
        lf = leaf(v)
        if lf is not None:
            state[label] = lf
            return
        seen.add(id(v))
        if isinstance(v, manim.Mobject):
            mobs[id(v)] = v
            if depth <= 2:
                for k, x in vars(v).items():
                    if k not in BASE_ATTRS and not k.startswith("__"):
                        visit(f"{label}.{k}", x, depth + 1)
            return
        if depth > 3:
            return
        if isinstance(v, dict):
            for k, x in list(v.items())[:2000]:
                visit(f"{label}[{k!r}]"[:120], x, depth + 1)
        elif isinstance(v, (list, tuple, set)):
            items = list(v)[:2000]
            if items and all(isinstance(x, manim.Mobject) for x in items):
                for x in items:
                    mobs[id(x)] = x
                return
            for i, x in enumerate(items):
                visit(f"{label}[{i}]", x, depth + 1)
        elif author(v) and hasattr(v, "__dict__"):
            for k, x in vars(v).items():
                visit(f"{label}.{k}", x, depth + 1)

    for label, v in roots(fn, mob):
        visit(label, v, 0)
    return state, mobs


def fingerprint(m):
    vals = []
    for p in ("points", "fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas"):
        x = m.__dict__.get(p)
        if isinstance(x, np.ndarray):
            vals.append((p, hashlib.blake2b(np.ascontiguousarray(x).tobytes(), digest_size=8).hexdigest()))
        elif x is not None:
            vals.append((p, repr(x)))
    for p in ("fill_color", "stroke_color", "fill_opacity", "stroke_opacity", "color"):
        if p in m.__dict__:
            vals.append((p, repr(m.__dict__[p])))
    return dict(vals)


def fam_fp(m):
    return tuple(tuple(sorted(fingerprint(x).items())) for x in m.get_family())


def ident(u):
    return f"{u['qualname']} @ {u['line']} on {u['mob']}"


def changed_props(a, b):
    return sorted({k for k in set(a) | set(b) if a.get(k) != b.get(k)})


def info(fn):
    f = getattr(fn, "__func__", fn)
    code = getattr(f, "__code__", None)
    if code is None:
        return {"qualname": getattr(fn, "__qualname__", type(fn).__name__), "line": None, "author": False}
    fn_path = os.path.realpath(code.co_filename)
    return {"qualname": f.__qualname__, "line": f"{os.path.relpath(fn_path, WORKP)}:{code.co_firstlineno}"
            if fn_path.startswith(WORKP) else f"manim:{f.__qualname__}", "author": fn_path.startswith(WORKP)}


_getattribute = object.__getattribute__


def reading(self, name):
    r = S.get("reading")
    if r is not None and name in PROPS:
        r[id(self)] = self
    return _getattribute(self, name)


def call(updater, mob, dt, timed):
    key = (id(updater), id(mob))
    u = S["ups"].get(key)
    if u is None:
        u = S["ups"][key] = dict(info(updater), mob=type(mob).__name__, calls=0, first_frame=S["frame"], attach=None,
                                 arrays={}, ext={}, ext_by={}, body_edits={}, writes={}, struct={}, keep=(updater, mob),
                                 prev_reads={}, prev_state=None, prev_seq=-1, prev_play=None, writers={},
                                 read_from={}, relation={}, attached=0, idle=0, last_draw=None,
                                 wobj={}, wrefs={}, robj=set(), copy_calls={}, copy_state={})
    state0, mobs = walk_state(updater, mob)
    # what changed since this updater's last call, by someone else
    if u["prev_state"] is not None:
        if u["prev_play"] == (S["play"], S["inplay"]) and any(
                u["prev_state"].get(label) not in (None, v) for label, v in state0.items()):
            u["ext_by"]["state, by another updater or the play"] = u["ext_by"].get("state, by another updater or the play", 0) + 1
        for oid, (m, fp) in u["prev_reads"].items():
            if fam_fp(m) == fp:
                continue
            fam_ids = [id(x) for x in m.get_family()]
            hits = [(fid, S["lastwrite"][fid]) for fid in fam_ids
                    if fid in S["lastwrite"] and S["lastwrite"][fid][1] > u["prev_seq"] and S["lastwrite"][fid][0] != key]
            if hits:
                by = "updater"
                for fid, ws in hits[:1]:
                    w = S["ups"].get(ws[0])
                    who = ident(w) if w else "?"
                    rel = "same object" if fid == oid else "holds the written object"
                    u["writers"][who + " | " + rel] = u["writers"].get(who + " | " + rel, 0) + 1
                    u["relation"][rel] = u["relation"].get(rel, 0) + 1
            elif any(x in S["anim"] for x in fam_ids) and S["inplay"]:
                by = "animation"
            elif u["prev_play"] != (S["play"], S["inplay"]):
                by = "body"
            else:
                by = "other"
            u["ext_by"][by] = u["ext_by"].get(by, 0) + 1
            u["ext"][type(m).__name__] = u["ext"].get(type(m).__name__, 0) + 1
    fam = {}
    for m in mobs.values():
        for x in m.get_family():
            fam[id(x)] = x
    before = {oid: fingerprint(m) for oid, m in fam.items()}
    S["reading"] = {}
    S["structural"] = []
    lw_before = dict(S["lastwrite"])
    manim.Mobject.__getattribute__ = reading
    try:
        if timed:
            updater(mob, dt)
        else:
            updater(mob)
    finally:
        del manim.Mobject.__getattribute__
        reads, struct = S["reading"], S["structural"]
        S["reading"] = S["structural"] = None
    S["seq"] += 1
    state1, mobs1 = walk_state(updater, mob)
    for label, v in state1.items():
        if state0.get(label) != v:
            a = u["arrays"].setdefault(label, {"kind": v[0], "shape": v[2], "dtype": v[3], "frames": []})
            if not a["frames"] or a["frames"][-1] != S["frame"]:
                a["frames"].append(S["frame"])
    written = 0
    for oid, m in {**reads, **mobs1}.items():
        if oid in before:
            ch = changed_props(before[oid], fingerprint(m))
            if ch:
                written += 1
                S["lastwrite"][oid] = (key, S["seq"])
                u["wrefs"][oid] = m
                wp = u["wobj"].setdefault(oid, set())
                wp.update(ch)
                for p in ch:
                    k2 = f"{type(m).__name__}.{p}"
                    u["writes"][k2] = u["writes"].get(k2, 0) + 1
    for s in struct:
        u["struct"][s] = u["struct"].get(s, 0) + 1
    u["calls"] += 1
    u["called_frame"] = S["frame"]
    u["prev_state"] = state1
    u["robj"].update(reads)
    if S.get("oncopy"):
        cls = S["oncopy"]
        u["copy_calls"][cls] = u["copy_calls"].get(cls, 0) + 1
        for label, v in state1.items():
            if state0.get(label) != v:
                root = label.split(":")[0].split(".")[0].split("[")[0]
                where = "argument or bound self" if root in ("arg", "self") else "closure or global"
                u["copy_state"][where] = u["copy_state"].get(where, 0) + 1
    for oid in reads:
        ws = lw_before.get(oid)
        src = "never written by an updater" if ws is None else "the step's own earlier write" if ws[0] == key else \
            ident(S["ups"][ws[0]]) if ws[0] in S["ups"] else "?"
        u["read_from"][src] = u["read_from"].get(src, 0) + 1
    u["prev_reads"] = {oid: (m, fam_fp(m)) for oid, m in reads.items()}
    u["prev_seq"] = S["seq"]
    u["prev_play"] = (S["play"], S["inplay"])


def update(self, dt=0, recursive=True):
    if not self.updating_suspended:
        for updater in self.updaters:
            timed = "dt" in inspect.signature(updater).parameters
            if S.get("cur") is None:
                S["cur"] = True
                try:
                    call(updater, self, dt, timed)
                finally:
                    S["cur"] = None
            elif timed:
                updater(self, dt)
            else:
                updater(self)
    if recursive:
        for submob in self.submobjects:
            submob.update(dt, recursive=recursive)
    return self


manim.Mobject.update = update


def structural(kind, orig):
    def wrapped(self, *a, **k):
        if S.get("structural") is not None:
            S["structural"].append(kind)
        return orig(self, *a, **k)
    return wrapped


manim.Scene.add = structural("scene.add", manim.Scene.add)
manim.Scene.remove = structural("scene.remove", manim.Scene.remove)
manim.Mobject.add = structural("mobject.add", manim.Mobject.add)
manim.Mobject.remove = structural("mobject.remove", manim.Mobject.remove)
_play = manim.Scene.play


def body_edits():
    """The scene's body between plays: each known updater's state now, against the end of the last play."""
    for u in S["ups"].values():
        snap = u.get("at_play_end")
        if snap is None:
            continue
        now, _ = walk_state(*u["keep"])
        for label, v in now.items():
            if snap.get(label) not in (None, v):
                u["body_edits"][label] = u["body_edits"].get(label, 0) + 1


def play(self, *a, **k):
    body_edits()
    S["play"] += 1
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1
        S["inplay"] = False
        S["anim"] = set()
        for u in S["ups"].values():
            u["at_play_end"] = walk_state(*u["keep"])[0]


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    r = _begin(self)
    ids = set()
    for a in self.animations or []:
        for name in ("mobject", "target_mobject", "starting_mobject"):
            m = getattr(a, name, None)
            if isinstance(m, manim.Mobject):
                ids |= {id(x) for x in m.get_family()}
    S["anim"] = ids
    return r


manim.Scene.begin_animations = begin_animations
_utt = manim.Scene.update_to_time


def anim_family():
    fam = {}
    for a in S.get("anims") or []:
        for name in ("mobject",):
            m = getattr(a, name, None)
            if isinstance(m, manim.Mobject):
                for x in m.get_family():
                    fam[id(x)] = (x, type(a).__name__)
    return fam


_scene_update = manim.Scene.update_mobjects


def scene_update(self, dt):
    pre = S.get("pre")
    if pre is not None:
        S["pre"] = None
        seq0 = S["seq_at_frame"]
        for oid, (x, cls, fp) in pre.items():
            ch = changed_props(fp, fingerprint(x))
            ws = S["lastwrite"].get(oid)
            if ch and not (ws and ws[1] > seq0):
                for prop in ch:
                    k = (oid, prop)
                    e = S["animwrites"].setdefault(k, {"cls": set(), "first": S["frame"], "last": S["frame"]})
                    e["cls"].add(cls)
                    e["last"] = S["frame"]
    return _scene_update(self, dt)


manim.Scene.update_mobjects = scene_update
_aum = Animation.update_mobjects


def anim_update_mobjects(self, dt):
    prev = S.get("oncopy")
    S["oncopy"] = type(self).__name__
    try:
        return _aum(self, dt)
    finally:
        S["oncopy"] = prev


Animation.update_mobjects = anim_update_mobjects


def update_to_time(self, t):
    S["frame"] += 1
    S["anims"] = list(self.animations or [])
    S["seq_at_frame"] = S["seq"]
    S["pre"] = {oid: (x, cls, fingerprint(x)) for oid, (x, cls) in anim_family().items()}
    r = _utt(self, t)
    for u in S["ups"].values():
        up, mob = u["keep"]
        if not u["author"] or u.get("called_frame") != S["frame"]:
            u["last_draw"] = None
            continue
        h = hash((fam_fp(mob), tuple(tuple(sorted(fingerprint(x).items())) for x in u["wrefs"].values())))
        if u["last_draw"] is not None:
            u["attached"] += 1
            u["idle"] += h == u["last_draw"]
        u["last_draw"] = h
    return r


manim.Scene.update_to_time = update_to_time


def ranges(fr):
    out_, start, prev = [], None, None
    for f in fr:
        if start is None:
            start = prev = f
        elif f == prev + 1:
            prev = f
        else:
            out_.append([start, prev]); start = prev = f
    if start is not None:
        out_.append([start, prev])
    return out_


def shared_writes(u):
    out_ = {}
    for oid, props in u["wobj"].items():
        for prop in props:
            e = S["animwrites"].get((oid, prop))
            if e and e["last"] >= u["first_frame"]:
                for cls in e["cls"]:
                    k = f"{prop} | {cls} | " + ("step reads this object" if oid in u["robj"] else "step does not read it")
                    out_[k] = out_.get(k, 0) + 1
    return out_


def emit_scene(err):
    body_edits()
    for u in S["ups"].values():
        out.write(json.dumps({"t": "updater", "scene": S["name"], "qualname": u["qualname"], "line": u["line"],
                              "author": u["author"], "mob": u["mob"], "calls": u["calls"], "first_frame": u["first_frame"],
                              "state": {k: {"kind": a["kind"], "shape": a["shape"], "dtype": a["dtype"],
                                            "frames_changed": len(a["frames"]), "frames": ranges(a["frames"])[:50]}
                                        for k, a in list(u["arrays"].items())[:200]},
                              "external": u["ext"], "external_by": u["ext_by"],
                              "body_edits": {k: n for k, n in u["body_edits"].items() if n},
                              "writes": u["writes"], "structural": u["struct"], "writers": u["writers"],
                              "relation": u["relation"], "read_from": u["read_from"],
                              "frames_attached": u["attached"], "frames_idle": u["idle"],
                              "shared_with_animation": shared_writes(u), "copy_calls": u["copy_calls"],
                              "copy_state": u["copy_state"]}) + "\n")
    out.write(json.dumps({"t": "scene", "scene": S["name"], "error": err, "plays": S["plays"], "frames": S["frame"] + 1,
                          "updaters": len(S["ups"])}) + "\n")
    out.flush()


FULL = MODE == "full"
if not FULL:
    _skip = CairoRenderer.update_skipping_status

    def update_skipping_status(self):
        _skip(self)
        self.skip_animations = True

    CairoRenderer.update_skipping_status = update_skipping_status


# MODE "full" (check 2): every frame through the release's loop, no raster; the clock counts every frame
def render(self, scene, time, moving_mobjects=None):
    if FULL:
        self.time += 1 / self.camera.frame_rate


def freeze_current_frame(self, duration):
    if FULL:
        dt = 1 / self.camera.frame_rate
        self.time += int(duration / dt) * dt


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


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
