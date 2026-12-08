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
      raster   the scene as written, rasterising the frames REQUEST names as the release
               composes them (the image of what it holds static at the play's start,
               with the moving objects drawn over it) and reading the colours REQUEST
               names with `measure.read`.

A play or wait is of whole frames when it shows exactly run_time x 30 frames; the frames
of any other are not recorded, and the record stops at `MAX_FRAMES` frames or `MAX_ROWS`
paths, with the play it stops in dropped.

The scene runs as it would under the release: the frame hooks keep the renderer's clock
(`Scene.time`) and its skipping of frames, and a scene that sets no random seed of its
own gets `SEED` in every run. A path that a `Transform` is carrying through in-between
shapes is recorded as no shape (A3 leaves those to the eye). A `Transform`'s in-between
is exactly defined, and its members stay shapes, when one of its start and target is the
other moved, turned, stretched or sheared (an affine image) and the points travel
straight or about given centres, or when one is the other moved, turned and scaled and
the points travel on arcs, in both cases turning about the axis out of the frame; with
any other path function, or before a member of a `Succession` has begun, nothing is
assumed.

The release keeps one Cairo drawing state for a whole scene, and a path with a cap or
joint style of its own leaves that style to every later stroke that has none. `plain`
reports whether a scene draws such a path; if it does, `raster` draws every frame as the
release would, so that the state a frame is drawn in is the release's.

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
    config.pixel_width, config.pixel_height, config.frame_rate = measure.WIDTH, measure.HEIGHT, FPS
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"


settle()
config.seed = SEED  # a scene that sets none takes this one when it is built; a script's own choice stands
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
draw, play, save_static = renderer.update_frame, renderer.play, renderer.save_static_frame_data
state = {"k": 0, "rows": 0, "static": False, "verdicts": {}, "styled": False}
EVERY = bool((REQUEST or {}).get("every"))


def frozen():
    try:
        return bool(scene.is_current_animation_frozen_frame())
    except Exception:
        return False


def update_frame(scene_, mobjects=None, **kwargs):
    """Rasterise only what a reading needs, and then exactly as the release does: the
    static image at a play's start, a wait's one frame, and the frames asked for."""
    if MODE == "raster" and (EVERY or state["static"] or state["k"] in wanted or frozen()):
        draw(scene_, mobjects, **kwargs)


def save_static_frame_data(scene_, static_mobjects):
    state["static"] = True
    try:
        return save_static(scene_, static_mobjects)
    finally:
        state["static"] = False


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


def image_of(source, target, similarity):
    """Whether `target`'s points are an affine image of `source`'s in the plane (moved,
    turned, stretched, sheared), or with `similarity` only moved, turned and scaled."""
    if source.shape != target.shape or not len(source):
        return source.shape == target.shape
    scale = max(1.0, float(np.abs(target[:, :2]).max()))
    if similarity:
        z, w = source[:, 0] + 1j * source[:, 1], target[:, 0] + 1j * target[:, 1]
        basis = np.stack([z, np.ones_like(z)], axis=1)
        fit = basis @ np.linalg.lstsq(basis, w, rcond=None)[0]
        return float(np.abs(fit - w).max()) <= 1e-6 * scale
    basis = np.concatenate([source[:, :2], np.ones((len(source), 1))], axis=1)
    fit = basis @ np.linalg.lstsq(basis, target[:, :2], rcond=None)[0]
    return float(np.abs(fit - target[:, :2]).max()) <= 1e-6 * scale


def exact(a):
    """Whether a begun `Transform` shows, between its ends, only images of one of them."""
    start, target = getattr(a, "starting_mobject", None), getattr(a, "target_copy", None)
    path = getattr(a, "path_func", None)
    where = (getattr(path, "__module__", ""), getattr(path, "__qualname__", ""))
    axis = np.asarray(getattr(a, "path_arc_axis", manim.OUT), dtype=float).reshape(-1)
    flat = len(axis) == 3 and abs(axis[0]) < 1e-9 and abs(axis[1]) < 1e-9  # turning in the frame's plane
    if where == ("manim.utils.bezier", "interpolate"):
        similarity = False
    elif where == ("manim.utils.paths", "path_along_circles.<locals>.path"):
        if not flat or np.ndim(getattr(a, "path_arc_centers", None)) != 1:  # one centre for every point
            return False
        similarity = False
    elif where == ("manim.utils.paths", "path_along_arc.<locals>.path"):
        if not flat:
            return False
        similarity = True
    else:
        return False
    if start is None or target is None:
        return False
    ss, tt = start.family_members_with_points(), target.family_members_with_points()
    return len(ss) == len(tt) and all(
        image_of(x.points, y.points, similarity) or image_of(y.points, x.points, similarity) for x, y in zip(ss, tt))


def morphing():
    """ids of the paths that `Transform`s of the current play carry through in-between
    shapes. A member of a `Succession` that has not begun yet is not looked at."""
    out, pending = set(), list(getattr(scene, "animations", None) or [])
    while pending:
        a = pending.pop()
        pending.extend(getattr(a, "animations", None) or [])
        if not isinstance(a, manim.Transform) or getattr(a, "starting_mobject", None) is None:
            continue
        known = state["verdicts"].get(id(a))  # one verdict for each time the animation begins
        if known is None or known[0] is not a or known[1] is not a.starting_mobject:
            known = state["verdicts"][id(a)] = (a, a.starting_mobject, exact(a))
        if not known[2]:
            out.update(id(m) for m in a.mobject.get_family())
    return out


def record(k, held):
    found, morph = [], morphing()
    for i, m in enumerate(members()):
        if m.cap_style != manim.CapStyleType.AUTO or m.joint_type != manim.LineJointType.AUTO:
            state["styled"] = True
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
                image = np.array(frame)  # what the release would write for this frame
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


renderer.add_frame, renderer.update_frame = add_frame, update_frame
renderer.play, renderer.save_static_frame_data = instrumented_play, save_static_frame_data
try:
    scene.render()
except Done:
    pass
if MODE == "raster":
    pathlib.Path(OUT).write_text(json.dumps({"readings": {str(k): v for k, v in readings.items()}}))
else:
    np.savez_compressed(OUT, rows=np.concatenate(rows) if rows else np.zeros((0, 17)),
                        stamps=np.array(stamps, dtype=float).reshape(-1, 6),
                        plays=np.array(plays, dtype=float).reshape(-1, 4), end=state["k"],
                        seed=-1 if scene.random_seed is None else int(scene.random_seed),
                        styled=state["styled"])
