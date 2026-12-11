"""Which updaters run on an animation's copies in the pinned release's scene loop, and whether they change
anything (V10's census, 2026-12-11). Run by drive.py under the pinned release's venv (`tests/parity/README.md`: Manim CE 0.20.1), on the owner's
reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository), each unit in the owner-set
driver's sandbox (`tests/parity/registration/owner_set.py`: no network, writes only in the run's directory).

    python -I instrument.py WORK MEDIA MODULE OUT MODE [SCENE ...]

MODE "census": the release's own skipping play (one step per play at t = run_time), to find the plays where a
copy carries a live updater. MODE "full": every frame at 30 fps through `Scene.play_internal` and
`update_to_time`, with only the raster stubbed (the renderer's clock still advances a frame per frame). For each
animation leaf and each mobject of `get_all_mobjects_to_update()` whose family holds a live updater, it
fingerprints the family (points, fill, stroke and background-stroke colours and opacities, widths) before and
after `update(dt)` and records the frames at which it changed. One JSON line per such (play, leaf, role), one per
play with any, one per scene; and, for each subject of a non-replacing Transform-family animation that carries a
live updater at a later frame, one `morphed` line (read by morph.py)."""
import hashlib, importlib.util, inspect, json, os, pathlib, socket, subprocess, sys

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
S = {"scene": None, "play": -1, "frame": -1, "recs": {}, "line": None, "fnmax": {}, "fnnow": {}, "fnname": {}, "frames": 0,
     "name": None, "pop": {}, "leaves": [], "cand": set(), "morphed": {}}
WORKP = os.path.realpath(WORK)


def fp1(m):
    h = hashlib.blake2b(digest_size=8)
    p = getattr(m, "points", None)
    if p is not None:
        h.update(np.ascontiguousarray(np.round(np.asarray(p, dtype=float), 6) + 0.0).tobytes())
    for a in ("fill_rgbas", "stroke_rgbas", "background_stroke_rgbas"):
        v = getattr(m, a, None)
        if v is not None:
            h.update(np.ascontiguousarray(np.round(np.asarray(v, dtype=float), 6) + 0.0).tobytes())
    for a in ("stroke_width", "background_stroke_width", "color", "z_index"):
        h.update(repr(getattr(m, a, None)).encode())
    return h.digest()


def fp(mob):
    fam = mob.get_family()
    return tuple(fp1(m) for m in fam)


def live(mob):
    return [(m, u) for m in mob.get_family() if not m.updating_suspended for u in m.updaters]


def uname(u):
    q = getattr(u, "__qualname__", type(u).__name__)
    code = getattr(u, "__code__", None)
    where = ""
    if code is not None:
        fn = os.path.realpath(code.co_filename)
        where = (os.path.relpath(fn, WORKP) if fn.startswith(WORKP) else "manim:" + pathlib.Path(fn).name) + f":{code.co_firstlineno}"
    return f"{q}@{where}"


def has_dt(u):
    try:
        return "dt" in inspect.signature(u).parameters
    except (TypeError, ValueError):
        return False


def role(a, mob):
    for r in ("starting_mobject", "target_mobject", "target_copy"):
        if getattr(a, r, None) is mob:
            return r
    return "other:" + type(mob).__name__


_upd = Animation.update_mobjects


def update_mobjects(self, dt):
    scene = S["scene"]
    for mob in self.get_all_mobjects_to_update():
        lv = live(mob)
        if not lv:
            mob.update(dt)
            continue
        before = fp(mob)
        if scene is not None:  # what else the copy's updaters change: the scene's other objects
            own = {id(x) for x in mob.get_family()}
            others = [x for x in scene.get_mobject_family_members() if id(x) not in own]
            sb = [fp1(x) for x in others]
        mob.update(dt)
        changed = fp(mob) != before
        side = sside = 0
        if scene is not None:  # split: the animation's own mobject (what interpolate then sets) and the rest
            selff = {id(x) for x in self.mobject.get_family()} if self.mobject is not None else set()
            for x, h in zip(others, sb):
                if fp1(x) != h:
                    if id(x) in selff:
                        sside += 1
                    else:
                        side += 1
        key = (S["play"], getattr(self, "_pl_leaf", -1), role(self, mob))
        r = S["recs"].get(key)
        if r is None:
            r = S["recs"][key] = {
                "play": S["play"], "leaf": getattr(self, "_pl_leaf", -1), "role": key[2],
                "anim": type(self).__name__, "mob": type(self.mobject).__name__ if self.mobject is not None else None,
                "group": getattr(self, "_pl_group", None), "top": getattr(self, "_pl_topgroup", None),
                "line": S["line"], "run_time": round(float(self.run_time), 4),
                "start_suspended": bool(getattr(getattr(self, "starting_mobject", None), "updating_suspended", False)),
                "self_suspended": bool(getattr(self.mobject, "updating_suspended", False)) if self.mobject is not None else None,
                "updaters": sorted({uname(u) for _, u in lv})[:6], "n_updaters": len(lv),
                "target_when": target_when(self), "obj_upd": getattr(self, "_pl_obj_upd", None),
                "target_pre_upd": getattr(self, "_pl_target_pre_upd", None),
                "dt": any(has_dt(u) for _, u in lv),
                "redraw": any("always_redraw" in getattr(u, "__qualname__", "") for _, u in lv),
                "calls": 0, "changed": [], "side": [], "side_self": [], "first_frame": S["frame"]}
        r["calls"] += 1
        if changed:
            r["changed"].append(S["frame"])
        if side:
            r["side"].append([S["frame"], side])
        if sside:
            r["side_self"].append(S["frame"])
        for m, u in lv:
            if has_dt(u):
                k = id(getattr(u, "__func__", u))
                S["fnnow"][k] = S["fnnow"].get(k, 0) + 1
                S["fnname"][k] = uname(u)


Animation.update_mobjects = update_mobjects
_uptt = manim.Scene.update_to_time


def update_to_time(self, t):
    S["frame"] += 1
    S["frames"] += 1
    S["fnnow"] = {}
    r = _uptt(self, t)
    for k, n in S["fnnow"].items():
        S["fnmax"][k] = max(S["fnmax"].get(k, 0), n)
    return r


manim.Scene.update_to_time = update_to_time
_begin = manim.Scene.begin_animations


WRITTEN = {"_MethodAnimation", "MoveToTarget"}  # the target is made when the call is written


def tag(anims, group, top, counter):
    for a in anims:
        a._pl_group, a._pl_topgroup = group, top
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            tag(subs, type(a).__name__, top or type(a).__name__, counter)
        else:
            a._pl_leaf = counter[0]
            counter[0] += 1
            mob = getattr(a, "mobject", None)
            a._pl_obj_upd = bool(mob is not None and any(m.updaters for m in mob.get_family()))
            pre = getattr(a, "target_mobject", None)
            a._pl_target_pre = pre
            a._pl_target_pre_upd = bool(pre is not None and any(m.updaters for m in pre.get_family()))
            S["leaves"].append(a)


def target_when(a):
    t = getattr(a, "target_mobject", None)
    if t is None:
        return "none"
    if t is getattr(a, "_pl_target_pre", None) and type(t) is not manim.Mobject:
        return "written" if type(a).__name__ in WRITTEN else "given"
    return "begin"


def begin_animations(self):
    S["leaves"] = []
    tag(self.animations or [], None, None, [0])
    return _begin(self)


manim.Scene.begin_animations = begin_animations
_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    S["frame"] = -1
    S["fnmax"], S["fnname"] = {}, {}
    f, line = sys._getframe(1), None
    while f is not None:  # the outermost frame in the owner's scripts: the scene's own line
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    S["line"] = line
    S["scene"] = self
    S["leaves"] = []
    try:
        return _play(self, *a, **k)
    finally:
        for lf in S["leaves"]:
            if (isinstance(lf, manim.Transform) and not getattr(lf, "replace_mobject_with_target_in_scene", False)
                    and lf.mobject is not None):
                w = S["morphed"].get(id(lf.mobject))
                if w is None:
                    w = S["morphed"][id(lf.mobject)] = {"mob": lf.mobject, "subj": [], "byplay": {}, "dtplays": set(),
                                                        "updaters": set()}
                w["subj"].append([type(lf).__name__, S["play"], line, target_when(lf)])
            key = "|".join([type(lf).__name__, "group" if lf._pl_group else "top",
                            "objupd" if lf._pl_obj_upd else "-", "tupd" if lf._pl_target_pre_upd else "-",
                            target_when(lf)])
            if lf._pl_obj_upd or lf._pl_target_pre_upd:
                S["cand"].add(S["play"])
            S["pop"][key] = S["pop"].get(key, 0) + 1
        recs = [r for r in S["recs"].values() if r["play"] == S["play"]]
        if recs:
            dtc = {S["fnname"][k]: n for k, n in S["fnmax"].items()}
            out.write(json.dumps({"t": "play", "scene": S["name"], "play": S["play"], "line": line,
                                  "frames": S["frame"] + 1, "dt_copies_per_frame_max": dtc}) + "\n")
            for r in recs:
                out.write(json.dumps(dict(r, t="rec", scene=S["name"])) + "\n")
            for k in [k for k, r in S["recs"].items() if r["play"] == S["play"]]:
                del S["recs"][k]
            out.flush()


manim.Scene.play = play
manim.Scene.add_sound = lambda self, *a, **k: None
_sup = manim.Scene.update_mobjects


def geo(mob):
    fam = [m for m in mob.get_family()]
    pts = [np.asarray(m.points, dtype=float) for m in fam if getattr(m, "points", None) is not None and len(m.points)]
    allp = np.concatenate(pts) if pts else np.zeros((0, 3))
    c = (allp.min(axis=0) + allp.max(axis=0)) / 2 if len(allp) else np.zeros(3)
    col = []
    for m in fam:
        for a in ("fill_rgbas", "stroke_rgbas", "background_stroke_rgbas"):
            v = getattr(m, a, None)
            if v is not None:
                col.append(np.asarray(v, dtype=float).ravel())
        col.append(np.asarray([getattr(m, "stroke_width", 0) or 0], dtype=float))
    return c, allp - c, np.concatenate(col) if col else np.zeros(0), len(fam)


def scene_update(self, dt):
    watch = []
    onscreen = {id(x) for x in self.get_mobject_family_members()} if S["morphed"] else set()
    for oid, w in S["morphed"].items():
        mob = w["mob"]
        if oid not in onscreen:  # updaters of what is off the scene run nowhere
            continue
        lv = live(mob)
        if lv:
            watch.append((w, mob, lv, geo(mob)))
    r = _sup(self, dt)
    for w, mob, lv, (c0, rel0, col0, n0) in watch:
        c1, rel1, col1, n1 = geo(mob)
        kinds = []
        if n1 != n0 or rel1.shape != rel0.shape:
            kinds.append("structure")
        else:
            if np.abs(c1 - c0).max(initial=0) > 1e-6:
                kinds.append("position")
            if rel1.size and np.abs(rel1 - rel0).max() > 1e-6:
                kinds.append("rotation-or-scale-or-shape")
        if col1.shape != col0.shape or (col1.size and np.abs(col1 - col0).max() > 1e-6):
            kinds.append("colour-or-opacity")
        bp = w["byplay"].setdefault(S["play"], {})
        bp["frames"] = bp.get("frames", 0) + 1
        if any(has_dt(u) for _, u in lv):
            w["dtplays"].add(S["play"])
        for u in {uname(u) for _, u in lv}:
            if len(w["updaters"]) < 6:
                w["updaters"].add(u)
        for k in kinds or ["none"]:
            bp[k] = bp.get(k, 0) + 1
    return r


manim.Scene.update_mobjects = scene_update  # no audio is read: the narration's files are not needed

FULL = MODE == "full"
if not FULL:
    _skip = CairoRenderer.update_skipping_status

    def update_skipping_status(self):
        _skip(self)
        self.skip_animations = True

    CairoRenderer.update_skipping_status = update_skipping_status


# no raster in either mode; in the full loop the renderer's clock still counts every frame
def render(self, scene, time, moving_mobjects=None):
    if FULL:
        self.time += 1 / self.camera.frame_rate


def freeze_current_frame(self, duration):
    if FULL:
        dt = 1 / self.camera.frame_rate
        self.time += int(duration / dt) * dt


def save_static_frame_data(self, scene, static_mobjects):
    self.static_image = None


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = save_static_frame_data
CairoRenderer.update_frame = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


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
    S.update(play=-1, frame=-1, recs={}, frames=0, name=cls.__name__, scene=None, pop={}, leaves=[], cand=set(), morphed={})
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    for w in S["morphed"].values():
        if w["byplay"]:
            out.write(json.dumps({"t": "morphed", "scene": cls.__name__, "mob": type(w["mob"]).__name__,
                                  "subj": w["subj"], "byplay": {str(k): v for k, v in w["byplay"].items()},
                                  "dtplays": sorted(w["dtplays"]), "updaters": sorted(w["updaters"])}) + "\n")
    out.write(json.dumps({"t": "scene", "scene": cls.__name__, "error": err, "morph_subjects": len(S["morphed"]), "plays": S["play"] + 1,
                          "frames": S["frames"], "leaves": S["pop"], "candidate_plays": sorted(S["cand"])}) + "\n")
    out.flush()
