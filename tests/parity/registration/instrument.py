#!/usr/bin/env python3
"""Runs one Manim scene under the pinned release and records what its frames hold
(C3 composite, "Parity registration", the owner set). `owner_set.py` drives it; it is
never run by hand on a scene that has not been through that driver's sandbox.

    <manim venv>/bin/python -I -B instrument.py MODE WORK MEDIA MODULE CLASS OUT [REQUEST]

MODE  plain    the scene as written, frame by frame, without rasterising: for every
               frame of its whole-frame plays and waits, each drawn path with its
               colours and box.
      scaled   the same with every typeset or imported outline scaled by `SCALE` when it
               is built. A shape whose box is the same in both runs does not depend on
               typesetting: A3's "placed by coordinates", decided without reading the scene.
      raster   the scene as written, rasterising the frames REQUEST names with Manim's
               Cairo camera and reading the colours it names with `measure.read`.

A play or wait is of whole frames when it shows exactly run_time x 30 frames; the frames
of any other are not recorded, and the record stops at `MAX_FRAMES` frames or `MAX_ROWS`
paths, with the play it stops in dropped.

The scene runs as it would under the release: the frame hooks keep the renderer's clock
(`Scene.time`) and its skipping of frames, and every run of a scene starts from the same
random seed. A path that a `Transform` is carrying through in-between shapes is recorded
as no shape (A3 leaves those to the eye): that is every member of a `Transform` whose
target is not its start moved and stretched along the axes, or that travels on an arc.

The boundary is the driver's sandbox, which holds for this process and whatever it
starts: no network, and no write outside the run's own directory. Disabling sockets and
refusing to start a program other than TeX, below, only make a scene that tries either
fail early with a message the driver can count; they are not the boundary.
"""
import importlib.util
import json
import os
import pathlib
import random
import socket
import subprocess
import sys

MODE, WORK, MEDIA, MODULE, CLASS, OUT = sys.argv[1:7]
REQUEST = json.loads(pathlib.Path(sys.argv[7]).read_text()) if len(sys.argv) > 7 else None
SCALE = 1.07
FPS = 30
SEED = 0
MAX_FRAMES = 5400
MAX_ROWS = 1_500_000
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}


def refuse(reason):
    pathlib.Path(OUT + ".refused").write_text(reason)
    sys.exit(0)


# ---- no route out, and no program but TeX
def _no_network(*a, **k):
    raise OSError("the parity instrument has no network")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network
_popen = subprocess.Popen


class Popen(_popen):
    def __init__(self, args, *a, **k):
        first = args if isinstance(args, str) else args[0]
        if pathlib.Path(str(first).split()[0]).name not in TEX_PROGRAMS:
            raise OSError("the parity instrument starts no program but TeX")
        super().__init__(args, *a, **k)


subprocess.Popen = Popen
os.system = os.popen = lambda *a, **k: (_ for _ in ()).throw(OSError("the parity instrument starts no program"))

HERE = pathlib.Path(__file__).resolve()
sys.path[:0] = [str(HERE.parents[1]), str(HERE.parent)]
import numpy as np  # noqa: E402

import manim  # noqa: E402
from manim import config  # noqa: E402

import measure  # noqa: E402
from shapes import SHAPES  # noqa: E402

assert manim.__version__ == "0.20.1", manim.__version__
os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]


def settle():
    config.seed = SEED  # a scene with no seed of its own takes this one when it is built
    config.pixel_width, config.pixel_height, config.frame_rate = measure.WIDTH, measure.HEIGHT, FPS
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"


settle()
if MODE == "scaled":
    from manim.mobject.svg.svg_mobject import SVGMobject

    _init = SVGMobject.__init__

    def scaled_init(self, *a, **k):
        _init(self, *a, **k)
        self.scale(SCALE)

    SVGMobject.__init__ = scaled_init

random.seed(SEED)  # for draws made while the module is imported
np.random.seed(SEED)  # noqa: NPY002
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
spec.loader.exec_module(module)
settle()  # a script may set the configuration when it is imported
cls = getattr(module, CLASS)
for special in (manim.ThreeDScene, manim.MovingCameraScene, manim.ZoomedScene):
    if issubclass(cls, special):
        refuse("camera")
if abs(config.frame_height - measure.FRAME_HEIGHT) > 1e-9 or abs(
        config.frame_width - measure.FRAME_HEIGHT * measure.WIDTH / measure.HEIGHT) > 1e-9:
    refuse("frame")


class Done(Exception):
    pass


scene = cls()
renderer = scene.renderer
draw, play = renderer.update_frame, renderer.play
renderer.update_frame = lambda *a, **k: None
state = {"k": 0, "rows": 0, "morph": (None, frozenset())}
rows, stamps, plays, readings = [], [], [], {}  # per recorded frame: its paths; (frame, frames held, background)
wanted = {int(k): v for k, v in (REQUEST or {}).get("frames", {}).items()}


def codes(colour):
    return tuple(int(round(255 * float(v))) for v in colour.to_rgb())


def solid(colours):
    """One colour, or None for a gradient."""
    return codes(colours[0]) if len(colours) == 1 else None


def background():
    cam = scene.camera
    return codes(manim.ManimColor(cam.background_color)), float(getattr(cam, "background_opacity", 1.0))


def members():
    return [m for top in scene.mobjects for m in top.family_members_with_points() if isinstance(m, manim.VMobject)]


def stretched(start, target, translation_only):
    """Whether `target`'s points are `start`'s moved and stretched along the axes."""
    if start.shape != target.shape:
        return False
    for axis in (0, 1):
        s, t = start[:, axis], target[:, axis]
        spread = float(s.max() - s.min()) if len(s) else 0.0
        if spread < 1e-9:
            if len(t) and float(t.max() - t.min()) > 1e-6:
                return False
            continue
        a = float((t.max() - t.min()) / spread)
        fits = [np.abs(sign * a * (s - s.mean()) + t.mean() - t).max() for sign in (1.0, -1.0)]
        if min(fits) > 1e-6 * max(1.0, spread) or (translation_only and (abs(a - 1.0) > 1e-6 or fits[0] > 1e-6)):
            return False
    return True


def morphing():
    """ids of the paths the current play's `Transform`s carry through in-between shapes."""
    current = getattr(scene, "animations", None)
    if state["morph"][0] is current:
        return state["morph"][1]
    out, pending = set(), list(current or [])
    while pending:
        a = pending.pop()
        pending.extend(getattr(a, "animations", None) or [])
        if not isinstance(a, manim.Transform):
            continue
        start, target = getattr(a, "starting_mobject", None), getattr(a, "target_copy", None)
        exact = start is not None and target is not None
        if exact:
            ss, tt = start.family_members_with_points(), target.family_members_with_points()
            arc = abs(float(getattr(a, "path_arc", 0.0) or 0.0)) > 1e-12
            exact = len(ss) == len(tt) and all(stretched(x.points, y.points, arc) for x, y in zip(ss, tt))
        if not exact:
            out.update(id(m) for m in a.mobject.get_family())
    state["morph"] = (current, frozenset(out))
    return state["morph"][1]


def record(k, held):
    found, morph = [], morphing()
    for i, m in enumerate(members()):
        shape = type(m).__name__ in SHAPES and type(m).__module__.startswith("manim.") and id(m) not in morph
        fill_op, stroke_op, width = float(m.get_fill_opacity()), float(m.get_stroke_opacity()), float(m.get_stroke_width())
        fill = solid(m.get_fill_colors()) if fill_op > 0 else None
        stroke = solid(m.get_stroke_colors()) if stroke_op > 0 and width > 0 else None
        gradient = (fill_op > 0 and fill is None) or (stroke_op > 0 and width > 0 and stroke is None)
        if shape:
            box = measure.ink_box(m.get_subpaths(), filled=fill_op > 0,
                                  stroke_width=width * 0.01 if stroke_op > 0 else 0.0)
        else:
            p = m.points[:, :2]
            box = (float(p[:, 0].min()), float(p[:, 1].min()), float(p[:, 0].max()), float(p[:, 1].max()))
        if box is None:
            continue
        found.append([k, i, SHAPES.index(type(m).__name__) if shape else -1, int(gradient),
                      *(fill or (-1, -1, -1)), fill_op, *(stroke or (-1, -1, -1)), stroke_op, width, *box])
    rows.append(np.array(found, dtype=float).reshape(-1, 17))
    stamps.append([k, held, *background()[0], background()[1]])
    state["rows"] += len(found)


def add_frame(frame, num_frames=1):
    if renderer.skip_animations:  # as the release's own `add_frame`: a skipped play shows no frame
        return
    renderer.time += num_frames * (1 / renderer.camera.frame_rate)  # `Scene.time` reads this clock
    for k in range(state["k"], state["k"] + num_frames):
        if MODE == "raster":
            if k in wanted:
                still, renderer.static_image = renderer.static_image, None
                draw(scene)
                renderer.static_image = still
                image = np.array(renderer.camera.pixel_array)
                bg, _ = background()
                readings[k] = [measure.read(image, tuple(q["colour"]), window=q["window"], background=bg)
                               for q in wanted[k]]
                if k == max(wanted):
                    state["k"] = k + 1
                    raise Done
        elif k == state["k"]:
            record(k, num_frames)  # a frozen frame is recorded once, with how long it is held
    state["k"] += num_frames
    if MODE != "raster" and (state["k"] > MAX_FRAMES or state["rows"] > MAX_ROWS):
        raise Done


def instrumented_play(scene_, *args, **kwargs):
    start, mark = state["k"], len(rows)
    try:
        play(scene_, *args, **kwargs)
    except Done:
        del rows[mark:], stamps[mark:]  # the play the record stops in is not known to be whole
        state["k"] = start
        raise
    n, run_time = state["k"] - start, float(scene_.duration)
    whole = abs(run_time * FPS - round(run_time * FPS)) < 1e-6 and n == round(run_time * FPS)
    plays.append([start, n, run_time, int(whole)])
    if not whole:
        del rows[mark:], stamps[mark:]


renderer.add_frame = add_frame
renderer.play = instrumented_play
try:
    scene.render()
except Done:
    pass
if MODE == "raster":
    pathlib.Path(OUT).write_text(json.dumps({"readings": {str(k): v for k, v in readings.items()}}))
else:
    np.savez_compressed(OUT, rows=np.concatenate(rows) if rows else np.zeros((0, 17)),
                        stamps=np.array(stamps, dtype=float).reshape(-1, 6),
                        plays=np.array(plays, dtype=float).reshape(-1, 4), end=state["k"], seed=SEED)
