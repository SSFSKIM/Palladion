"""The leaves of every play by subject: which plays hold two or more `.animate` leaves (`_MethodAnimation`) on
one mobject, and whether they share one target object (each `.animate` builder replaces its mobject's one
`target` when it is written; MoveToTarget captures it when the builder is built), and the members after the
first of a Succession or a lagged group that are `_MethodAnimation`s (V10's census, 2026-12-11). Under the
release's skipping play. Run by drive.py under the pinned release's venv (`tests/parity/README.md`: Manim CE
0.20.1), on the owner's reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository),
each unit in the owner-set driver's sandbox (`tests/parity/registration/owner_set.py`).

    python -I leaves.py WORK MEDIA MODULE OUT census [SCENE ...]

One `play` line per play with any `_MethodAnimation` leaf: per leaf, depth first, its class, its mobject's and
target's ids (as small per-scene ordinals), its enclosing group's class, lag_ratio and member index; one line
per scene."""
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
S = {"play": -1, "name": None, "plays": 0, "ids": {}}


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


def ordinal(x):
    """A small per-scene ordinal for an object, kept by reference so an id is not reused while counted."""
    if x is None:
        return None
    k = id(x)
    if k not in S["ids"]:
        S["ids"][k] = (len(S["ids"]), x)
    return S["ids"][k][0]


def plain(v):
    """A method argument as JSON: arrays and numbers rounded, a mobject by its ordinal, else its type."""
    if isinstance(v, manim.Mobject):
        return f"mob#{ordinal(v)}"
    if isinstance(v, manim.ManimColor):
        return v.to_hex(with_alpha=True)
    if isinstance(v, np.ndarray):
        return [round(float(x), 9) for x in v.ravel()]
    if isinstance(v, (int, float, np.floating, np.integer)):
        return round(float(v), 9)
    if isinstance(v, str) or v is None or isinstance(v, bool):
        return v
    if isinstance(v, (list, tuple)):
        return [plain(x) for x in v]
    return type(v).__name__


def methods(a):
    """A `_MethodAnimation`'s builder calls: (method, args, kwargs) each."""
    out_ = []
    for m in getattr(a, "methods", None) or []:
        out_.append([getattr(m.method, "__name__", "?"), plain(list(m.args)), {k: plain(v) for k, v in m.kwargs.items()}])
    return out_


def walk(anims, group=None, out_=None):
    out_ = [] if out_ is None else out_
    for i, a in enumerate(anims):
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            walk(subs, (type(a).__name__, float(a.lag_ratio), i if group else None), out_)
        else:
            out_.append({"cls": type(a).__name__, "mob": ordinal(getattr(a, "mobject", None)),
                         "target": ordinal(getattr(a, "target_mobject", None)),
                         "group": group[0] if group else None, "lag": group[1] if group else None, "index": i,
                         **({"methods": methods(a)} if type(a).__name__ == "_MethodAnimation" else {})})
    return out_


_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    S["line"] = owner_line()
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    leaves = walk(self.animations or [])
    if any(l["cls"] == "_MethodAnimation" for l in leaves):
        out.write(json.dumps({"t": "play", "scene": S["name"], "play": S["play"], "line": S["line"], "leaves": leaves}) + "\n")
    return _begin(self)


manim.Scene.begin_animations = begin_animations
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
    S.update(play=-1, name=cls.__name__, plays=0, ids={})
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    out.write(json.dumps({"t": "scene", "scene": cls.__name__, "error": err, "plays": S["plays"]}) + "\n")
    out.flush()
