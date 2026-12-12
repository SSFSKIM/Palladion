"""Later list edits through member lists a Transform's alignment changed (V10's census, 2026-12-11). Run by drive.py under the pinned release's venv (`tests/parity/README.md`: Manim CE 0.20.1), on the owner's
reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository), each unit in the owner-set
driver's sandbox (`tests/parity/registration/owner_set.py`: no network, writes only in the run's directory).

    python -I lists.py WORK MEDIA MODULE OUT MODE [SCENE ...]

MODE "census": the release's own skipping play. MODE "full": every frame through the release's loop with the
raster stubbed and the renderer's clock counting every frame (the check of the narrow scenes, and the remove
rerun). At each Transform-family begin, the subject's family is snapshot (each member's submobject list by id,
and whether it has points) before and after the release's own begin (`align_data`); a member whose list changed,
a padding copy gained, or a member with points pushed under a new group is recorded (`aligned`), and the begin is
counted by class, by whether its object stays or is replaced, and by whether the family changed. At later plays,
`Scene.replace(x, ...)`, `Scene.remove(x)`, `ShowSubmobjectsOneByOne(g)` and `TransformMatchingShapes/Tex(src,
...)` are checked by object identity against those families (`hit`: a strict member for replace and remove). For
each `Scene.remove` of a strict member or of the owner, a `split` line says whether the object stands on the
scene's own list, whether it is a padding copy, the scene-list member that held it, and what the list gains in
its place (members, padding copies among them, with points or not), with a serial for the remove call."""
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
S = {"tb": {}, "inplay": False, "play": -1, "line": None, "recs": [], "plays": 0, "leaves": C.Counter(), "name": None, "classes": []}


def snap(mob):
    return {id(m): (tuple(id(s) for s in m.submobjects), bool(len(getattr(m, "points", ())))) for m in mob.get_family()}


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


_tbegin = manim.Transform.begin


def tbegin(self):
    mob = self.mobject
    before = snap(mob) if mob is not None else {}
    r = _tbegin(self)
    if mob is None:
        return r
    after = snap(mob)
    changed, gained, pushed, gained_ids = set(), 0, 0, set()
    for i, (subs, pts) in after.items():
        if i not in before:
            gained += 1
            gained_ids.add(i)
            continue
        bsubs, bpts = before[i]
        if subs != bsubs:
            changed.add(i)
        if bpts and not pts:
            pushed += 1
            changed.add(i)
    key = "|".join([type(self).__name__, "replaced" if getattr(self, "replace_mobject_with_target_in_scene", False)
                    else "stays", "changed" if changed else "unchanged"])
    S["tb"][key] = S["tb"].get(key, 0) + 1
    if changed:
        rec = {"play": S["play"], "cls": type(self).__name__, "line": S["line"], "a": mob, "changed": changed,
               "gained": gained, "pushed": pushed, "mob": type(mob).__name__, "gained_ids": gained_ids}
        S["recs"].append(rec)
        out.write(json.dumps({"t": "aligned", "scene": S["name"], "play": S["play"], "cls": rec["cls"],
                              "line": S["line"], "mob": rec["mob"], "changed": len(changed), "gained": gained,
                              "pushed": pushed}) + "\n")
    return r


manim.Transform.begin = tbegin


def strict(rec, x):
    fam = rec["a"].get_family()
    return any(m is x for m in fam[1:])


def parent_changed(rec, x):
    for m in rec["a"].get_family():
        if any(s is x for s in m.submobjects):
            return id(m) in rec["changed"]
    return False


def hit(kind, x, extra=None):
    for rec in S["recs"]:  # a later edit: in a later play, or between plays after the transform's
        if not (rec["play"] < S["play"] or (rec["play"] == S["play"] and not S["inplay"])):
            continue
        inside = strict(rec, x) if kind in ("replace", "remove") else (
            x is rec["a"] or strict(rec, x) or any(id(m) in rec["changed"] for m in x.get_family()))
        if not inside:
            continue
        out.write(json.dumps({"t": "hit", "kind": kind, "scene": S["name"], "play": S["play"], "in_play": S["inplay"],
                              "line": owner_line(), "by": S["classes"] if S["inplay"] else [], "first_play": rec["play"], "first_cls": rec["cls"],
                              "first_line": rec["line"], "x": type(x).__name__,
                              "parent_list_changed": parent_changed(rec, x) if kind in ("replace", "remove") else None,
                              **(extra or {})}) + "\n")


_replace = manim.Scene.replace


def replace(self, old, new):
    hit("replace", old)
    return _replace(self, old, new)


manim.Scene.replace = replace
_remove = manim.Scene.remove


def later(rec):
    return rec["play"] < S["play"] or (rec["play"] == S["play"] and not S["inplay"])


def top_of(scene, x):
    """the member of the scene's own list whose family holds x (x itself when x is on the list)"""
    for m in scene.mobjects:
        if any(f is x for f in m.get_family()):
            return m
    return None


def remove(self, *mobs):
    if S["play"] < 0:
        return _remove(self, *mobs)
    for x in mobs:
        hit("remove", x)
    S["rcall"] = S.get("rcall", 0) + 1
    # the split question (C3's rerun): for each removed object that is a strict member or the owner of a changed family
    notes = []
    for x in mobs:
        for rec in S["recs"]:
            if not later(rec):
                continue
            if x is rec["a"]:
                kind = "owner"
            elif strict(rec, x):
                kind = "member"
            else:
                continue
            top = top_of(self, x)
            notes.append((x, rec, kind, top, [id(m) for m in self.mobjects]))
    r = _remove(self, *mobs)
    after = self.mobjects
    for x, rec, kind, top, before in notes:
        bset = set(before)
        new = [m for m in after if id(m) not in bset]
        out.write(json.dumps({
            "t": "split", "call": S["rcall"], "nmobs": len(mobs), "kind": kind, "scene": S["name"], "play": S["play"], "in_play": S["inplay"],
            "line": owner_line(), "by": S["classes"] if S["inplay"] else [], "first_play": rec["play"],
            "first_cls": rec["cls"], "first_line": rec["line"], "x": type(x).__name__, "x_padding": id(x) in rec["gained_ids"],
            "on_list": top is x,  # x on the scene's own list: Manim drops it there and splits nothing
            "top": None if top is None else ("x" if top is x else "owner" if top is rec["a"] else type(top).__name__),
            "top_in_family": top is not None and any(f is top for f in rec["a"].get_family()),
            "top_still_on": top is not None and any(m is top for m in after),
            "inserted": len(new), "inserted_padding": sum(1 for m in new if id(m) in rec["gained_ids"]),
            "inserted_with_points": sum(1 for m in new if len(getattr(m, "points", ())) > 0),
            "inserted_padding_with_points": sum(1 for m in new if id(m) in rec["gained_ids"] and len(getattr(m, "points", ())) > 0),
        }) + "\n")
    return r


manim.Scene.remove = remove
_sobo = manim.ShowSubmobjectsOneByOne.__init__


def sobo(self, group, *a, **k):
    hit("ShowSubmobjectsOneByOne", group)
    return _sobo(self, group, *a, **k)


manim.ShowSubmobjectsOneByOne.__init__ = sobo
for cls in (manim.TransformMatchingShapes, manim.TransformMatchingTex):
    def make(orig, name):
        def init(self, mobject, target_mobject, *a, **k):
            hit(name, mobject)
            return orig(self, mobject, target_mobject, *a, **k)
        return init
    cls.__init__ = make(cls.__init__, cls.__name__)


def leaves(anims):
    outl = []
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            outl += leaves(subs)
        else:
            outl.append(type(a).__name__)
    return outl


_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    S["line"] = owner_line()
    S["classes"] = []
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1
        S["inplay"] = False


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    names = leaves(self.animations or [])
    S["classes"] = names
    S["leaves"].update(names)
    return _begin(self)


manim.Scene.begin_animations = begin_animations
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
    S.update(inplay=False, play=-1, line=None, recs=[], plays=0, leaves=C.Counter(), name=cls.__name__, classes=[], tb={})
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    out.write(json.dumps({"t": "scene", "scene": cls.__name__, "error": err, "plays": S["plays"],
                          "leaves": dict(S["leaves"]), "transform_begins": S["tb"]}) + "\n")
    out.flush()
