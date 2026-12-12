"""Each lone wait's static verdict in the pinned release, and what attachment alone would say; and the objects
that hold an updater while off the scene's family across a play (V10's census, 2026-12-11). Under the release's
skipping play. Run by drive.py under the pinned release's venv (`tests/parity/README.md`: Manim CE 0.20.1), on the owner's
reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository), each unit in the owner-set
driver's sandbox (`tests/parity/registration/owner_set.py`: no network, writes only in the run's directory).

    python -I waits.py WORK MEDIA MODULE OUT census [SCENE ...]

Per wait (`Scene.should_update_mobjects`, which the release calls for a lone Wait only): Manim's verdict;
whether frozen_frame was given; A, whether an object that took a time-based updater through `add_updater` and
still holds one is off the scene's family; the family's dt holders, live and suspended; the scene's other reasons
to update; and D, whether the wait's two frame counts (`int(d * fps)` and `len(np.arange(0, d, 1 / fps))`) differ,
at 30 and at 15 fps. Per object with an updater, from its membership at every play's begin: `first_entry` (off
across a run of plays before it first joined, the updater held throughout and still at entry), `return` (the
same after it had left) and `leaves_for_good` (off from some play to the scene's end, holding an updater); an
object never on the scene is not recorded."""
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
S = {"play": -1, "name": None, "plays": 0, "held": {}, "waits": 0, "tracked": {}, "attach": {}, "line": None}


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


def has_dt(u):
    try:
        return "dt" in inspect.signature(u).parameters
    except (TypeError, ValueError):
        return False


_add_updater = manim.Mobject.add_updater


def add_updater(self, update_function, *a, **k):
    r = _add_updater(self, update_function, *a, **k)
    t = S["tracked"].setdefault(id(self), {"obj": self, "rows": []})
    S["attach"].setdefault((id(self), id(update_function)), (owner_line(), S["play"], update_function))
    if has_dt(update_function):
        S["held"][id(self)] = self  # kept by reference: an id is not reused while it lives here
    return r


manim.Mobject.add_updater = add_updater
_should = manim.Scene.should_update_mobjects


def frames(d, fps):
    return int(d / (1 / fps)), len(np.arange(0, d, 1 / fps))


def should_update_mobjects(self):
    w = self.animations[0]
    explicit = w.is_static_wait is not None  # frozen_frame given by the author
    verdict = _should(self)
    fam = {id(x) for x in self.get_mobject_family_members()}
    holders = [m for m in S["held"].values() if m.has_time_based_updater()]
    off = [m for m in holders if id(m) not in fam]
    on = [m for m in holders if id(m) in fam]
    on_live = [m for m in on if not m.updating_suspended]
    other_reason = bool(self.always_update_mobjects or self.updaters or w.stop_condition is not None)
    # any family member with a dt updater that add_updater did not attach (a copy that carries one)
    fam_dt = [x for x in self.get_mobject_family_members() if x.has_time_based_updater()]
    d = float(w.run_time)
    f30, f15 = frames(d, 30), frames(d, 15)
    S["waits"] += 1
    out.write(json.dumps({"t": "wait", "scene": S["name"], "play": S["play"], "line": owner_line(), "duration": d,
                          "explicit": explicit,
                          "static": not verdict, "A": bool(off), "off": len(off), "on": len(on), "on_live": len(on_live),
                          "fam_dt": len(fam_dt), "fam_dt_live": sum(1 for x in fam_dt if not x.updating_suspended),
                          "other_reason": other_reason, "D30": f30[0] != f30[1], "D15": f15[0] != f15[1],
                          "frames30": f30, "frames15": f15}) + "\n")
    return verdict


manim.Scene.should_update_mobjects = should_update_mobjects
_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    r = _begin(self)
    fam = {id(x) for x in self.get_mobject_family_members()}
    line = owner_line()
    for oid, t in S["tracked"].items():
        ups = [u for u in t["obj"].updaters]
        t["rows"].append((S["play"], oid in fam, tuple(id(u) for u in ups), any(has_dt(u) for u in ups), line))
    return r


manim.Scene.begin_animations = begin_animations


def classify(t):
    """Cases of an object that carries an updater while off the scene across a play and is later on with
    it still attached: `first_entry` (before it first joined) and `return` (after it had left), and
    `leaves_for_good` (off with an updater from some play to the scene's end)."""
    rows, out_ = t["rows"], []
    seen_on = False
    k = 0
    while k < len(rows):
        play, on, ups, dt, line = rows[k]
        if on:
            seen_on = True
            k += 1
            continue
        j = k  # a run of plays off the scene
        while j < len(rows) and not rows[j][1]:
            j += 1
        held = set(rows[k][2])
        for r in rows[k:j]:
            held &= set(r[2])
        if held and j < len(rows):
            still = held & set(rows[j][2])
            if still:
                uid = next(iter(still))
                a = S["attach"].get((id(t["obj"]), uid), (None, None, None))
                out_.append({"kind": "return" if seen_on else "first_entry", "off_from": rows[k][0], "on_at": rows[j][0],
                             "entry_line": rows[j][4], "attach_line": a[0],
                             "dt": any(has_dt(a[2]) for _ in [0]) if a[2] is not None else rows[j][3]})
        elif j == len(rows) and seen_on and rows[k][2]:
            uid = rows[k][2][0]
            a = S["attach"].get((id(t["obj"]), uid), (None, None, None))
            out_.append({"kind": "leaves_for_good", "off_from": rows[k][0], "left_line": rows[k - 1][4] if k else None,
                         "attach_line": a[0], "dt": has_dt(a[2]) if a[2] is not None else rows[k][3]})
        k = j
    return out_
_skip = CairoRenderer.update_skipping_status


def update_skipping_status(self):
    _skip(self)
    self.skip_animations = True


CairoRenderer.update_skipping_status = update_skipping_status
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
    S.update(play=-1, name=cls.__name__, plays=0, held={}, waits=0, tracked={}, attach={})
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    for t in S["tracked"].values():
        for c in classify(t):
            out.write(json.dumps(dict(c, t="offscene", scene=cls.__name__, obj=type(t["obj"]).__name__)) + "\n")
    out.write(json.dumps({"t": "scene", "scene": cls.__name__, "error": err, "plays": S["plays"],
                          "waits": S["waits"]}) + "\n")
    out.flush()
