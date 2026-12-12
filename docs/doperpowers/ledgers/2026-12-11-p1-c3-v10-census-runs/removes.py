"""Every `Scene.remove`: whether its subject is on the scene's lists (itself, or inside a listed entry, as the
release's `restructure_mobjects` reads them), and, where it is not, how many members of its family are on them and
whether any of those is drawn (V10's census, 2026-12-11). Under the release's skipping play. Run by drive.py under
the pinned release's venv (`tests/parity/README.md`: Manim CE 0.20.1), on the owner's reference set at
~/.local/share/palladion-manim-ref/ (never copied into the repository), each unit in the owner-set driver's
sandbox (`tests/parity/registration/owner_set.py`).

    python -I removes.py WORK MEDIA MODULE OUT census [SCENE ...]

One `remove` line per subject of a call: inside a play (a remover's clean-up) or between plays, the call line
and a call serial, the subject's class, and where it stands: `listed` (an entry of the lists itself), `inside` (in
the family of an entry, which the release splits; the entry's class), or `off`, with its family members on the
lists (counted once each, the subject excluded) and those of them drawn (a member with points whose fill or
stroke opacity is above 0, itself or any member of its own family). Per call: whether the lists changed, the
entries lost and gained, and the gained entries drawn. One line per scene."""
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
S = {"play": -1, "name": None, "plays": 0, "inplay": False}


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


def listed(scene):
    """Every mobject the lists hold, itself or inside a listed entry."""
    ids = set()
    for name in ("mobjects", "foreground_mobjects"):
        for m in getattr(scene, name):
            ids.update(id(x) for x in m.get_family())
    return ids


def drawn(m):
    for x in m.get_family():
        if not isinstance(x, manim.VMobject) or not len(getattr(x, "points", ())):
            continue
        if x.get_fill_opacity() > 0 or x.get_stroke_opacity() > 0:
            return True
    return False


_remove = manim.Scene.remove


def entries(scene):
    return [m for name in ("mobjects", "foreground_mobjects") for m in getattr(scene, name)]


def remove(self, *mobs):
    S["call"] = S.get("call", 0) + 1
    on = listed(self)
    before = entries(self)
    notes = []
    for x in mobs:
        fam = x.get_family()
        if any(e is x for e in before):
            notes.append({"subject": "listed", "cls": type(x).__name__})
            continue
        holder = next((e for e in before if any(f is x for f in e.get_family())), None)
        if holder is not None:
            notes.append({"subject": "inside", "cls": type(x).__name__, "holder": type(holder).__name__})
            continue
        members = [m for m in fam[1:] if id(m) in on]
        notes.append({"subject": "off", "cls": type(x).__name__, "members_on": len(members),
                      "members_on_drawn": sum(1 for m in members if drawn(m)), "family": len(fam)})
    r = _remove(self, *mobs)
    after = entries(self)
    bset, aset = {id(m) for m in before}, {id(m) for m in after}
    gained = [m for m in after if id(m) not in bset]
    line = owner_line()
    for n in notes:
        out.write(json.dumps({"t": "remove", "scene": S["name"], "play": S["play"], "in_play": S["inplay"],
                              "line": line, "call": S["call"], "nmobs": len(mobs),
                              "changed": [id(m) for m in before] != [id(m) for m in after],
                              "entries_lost": sum(1 for m in before if id(m) not in aset), "entries_gained": len(gained),
                              "gained_drawn": sum(1 for m in gained if drawn(m)), **n}) + "\n")
    return r


manim.Scene.remove = remove
_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1
        S["inplay"] = False


manim.Scene.play = play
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
    S.update(play=-1, name=cls.__name__, plays=0, inplay=False)
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    out.write(json.dumps({"t": "scene", "scene": cls.__name__, "error": err, "plays": S["plays"]}) + "\n")
    out.flush()
