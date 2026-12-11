"""One animation leaf's object per frame in the pinned release's real loop, beside the frozen model (the same
play with no copy updated: `Animation.update_mobjects` does nothing in that play only); V10's census, 2026-12-11,
item 3 of the suspension ruling. Same sandbox and guards as instrument.py. Run by drive.py under the pinned release's venv (`tests/parity/README.md`: Manim CE 0.20.1), on the owner's
reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository), each unit in the owner-set
driver's sandbox (`tests/parity/registration/owner_set.py`: no network, writes only in the run's directory).

    python -I track.py WORK MEDIA MODULE OUT SCENE PLAY LEAF

The scene is rendered twice in one process (seeded alike); after each `update_to_time` of play PLAY, and once
after it, the leaf's own mobject is read: every point-bearing member's points, and its fill and stroke opacities."""
import importlib.util, json, os, pathlib, socket, subprocess, sys

WORK, MEDIA, MODULE, OUT, SCENE, PLAY, LEAF = sys.argv[1:8]
PLAY, LEAF = int(PLAY), int(LEAF)
OUT = os.path.abspath(OUT)
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}


def _no_network(*a, **k):
    raise OSError("no network")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network
_popen = subprocess.Popen


class Popen(_popen):
    def __init__(self, args, *a, **k):
        first = args if isinstance(args, str) else args[0]
        if pathlib.Path(str(first).split()[0]).name not in TEX_PROGRAMS:
            raise OSError("no program but TeX")
        super().__init__(args, *a, **k)


subprocess.Popen = Popen
os.system = os.popen = lambda *a, **k: (_ for _ in ()).throw(OSError("no program"))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402

S = {"play": -1, "freeze": False, "leafanim": None, "rows": []}
_upd = Animation.update_mobjects


def update_mobjects(self, dt):
    if S["freeze"] and S["play"] == PLAY:
        return
    _upd(self, dt)


Animation.update_mobjects = update_mobjects


def tag(anims, counter):
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            tag(subs, counter)
        else:
            if S["play"] == PLAY and counter[0] == LEAF:
                S["leafanim"] = a
            counter[0] += 1


_begin = manim.Scene.begin_animations


def begin_animations(self):
    tag(self.animations or [], [0])
    return _begin(self)


manim.Scene.begin_animations = begin_animations


def read():
    a = S["leafanim"]
    if a is None or a.mobject is None:
        return None
    fam = [m for m in a.mobject.get_family() if m.has_points()]
    pts = [np.array(m.points) for m in fam]
    op = []
    for m in fam:
        try:
            op.append([float(np.max(m.get_fill_opacities())) if len(m.get_fill_opacities()) else 0.0,
                       float(np.max(m.get_stroke_opacities())) if len(m.get_stroke_opacities()) else 0.0])
        except Exception:
            op.append([float(getattr(m, "opacity", 1.0) or 0), 0.0])
    return pts, op


_uptt = manim.Scene.update_to_time


def update_to_time(self, t):
    r = _uptt(self, t)
    if S["play"] == PLAY:
        S["rows"].append(read())
    return r


manim.Scene.update_to_time = update_to_time
_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    try:
        return _play(self, *a, **k)
    finally:
        if S["play"] == PLAY:
            S["rows"].append(read())
            S["done"] = True


manim.Scene.play = play
manim.Scene.add_sound = lambda self, *a, **k: None


def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    self.time += int(duration / dt) * dt


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, *a, **k: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None


class Stop(Exception):
    pass


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]
settle()
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
spec.loader.exec_module(module)
cls = getattr(module, SCENE)
_wait = manim.Scene.play


def run(freeze):
    settle()
    np.random.seed(0)
    S.update(play=-1, freeze=freeze, leafanim=None, rows=[], done=False)
    orig = manim.Scene.play

    def stop_after(self, *a, **k):  # stop the scene once the play is read: later plays cost time only
        r = orig(self, *a, **k)
        if S.get("done"):
            raise Stop
        return r
    manim.Scene.play = stop_after
    try:
        cls().render()
    except Stop:
        pass
    finally:
        manim.Scene.play = orig
    return S["rows"], (type(S["leafanim"]).__name__ if S["leafanim"] else None)


real, kind = run(False)
frozen, _ = run(True)
per = []
for k, (a, b) in enumerate(zip(real, frozen)):
    if a is None or b is None:
        per.append(None)
        continue
    (pa, oa), (pb, ob) = a, b
    same = len(pa) == len(pb) and all(x.shape == y.shape for x, y in zip(pa, pb))
    if same and pa:
        disp = max(float(np.max(np.linalg.norm(x - y, axis=1))) for x, y in zip(pa, pb))
    else:
        ca = np.mean([x.mean(axis=0) for x in pa], axis=0) if pa else np.zeros(3)
        cb = np.mean([y.mean(axis=0) for y in pb], axis=0) if pb else np.zeros(3)
        disp = float(np.linalg.norm(ca - cb))
    opg = max((max(abs(x[0] - y[0]), abs(x[1] - y[1])) for x, y in zip(oa, ob)), default=0.0)
    cr = np.mean(np.concatenate(pa), axis=0) if pa else None
    cf = np.mean(np.concatenate(pb), axis=0) if pb else None
    per.append({"frame": k, "disp": round(disp, 5), "opacity_gap": round(opg, 4), "structure_same": same,
                "centre_real": None if cr is None else np.round(cr[:2], 4).tolist(),
                "centre_frozen": None if cf is None else np.round(cf[:2], 4).tolist(),
                "op_real": round(max((max(x) for x in oa), default=0), 4), "op_frozen": round(max((max(y) for y in ob), default=0), 4)})
good = [p for p in per if p]
json.dump({"scene": SCENE, "play": PLAY, "leaf": LEAF, "anim": kind, "rows": [len(real), len(frozen)],
           "max_disp": max((p["disp"] for p in good), default=None),
           "max_opacity_gap": max((p["opacity_gap"] for p in good), default=None), "frames": per}, open(OUT, "w"))
