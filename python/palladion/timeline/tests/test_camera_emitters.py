"""Every part of the SDK that writes a World or box read, or a morph, under a moved 2D
camera (C3 AD4, the camera's content group): the package it writes satisfies `V1`'s
rules on `Composition.view_group` (`pld-ir build` runs them) and draws, in the group's
coordinates, exactly what the same scene draws with no camera, frame by frame. So every
read those parts write answers in the scene's (pre-camera) coordinates, as Manim's
`MovingCameraScene` computes them.

`V1`'s rules, which `pld-ir build` checks for each case here: (a) a World or box read of
the group or of anything under it is framed at the group or below; (b) no box read of a
node that holds the group; (c) under the group only groups, trackers and Screen 2D draws,
nothing placed by avoidance; (d) the group and its holders are not laid out; (e) a Morph
and both its endpoints on one side of the group, no endpoint holding it; (f) no Rotation on
the group or a holder but the constant identity. Layout containers under the group (c, d)
arrive with `V8`'s Head 2: those scenes are strict xfails here, and the SDK refuses nothing
for them.

Each case also names the read sites it reaches (`SITES`), recorded as it builds, so the
audit's claim that a site is covered rests on the site having run."""

from __future__ import annotations

import json
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL
from palladion.core import Node
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.timeline import view as V
from palladion.timeline.animation import Animation

FPS = 10
RUN = 1.0


class Frame(Animation):
    """The camera's frame animated as `camera.frame.animate...` does (`frame_changes`)."""

    def __init__(self, scene, carrier, **to):
        super().__init__(carrier, rate_func=linear, run_time=RUN)
        self.scene, self.to = scene, to

    def changes(self):
        return V.frame_changes(self.scene, **self.to)


# -- the cases: each adds content to `s` and returns the animations played together ---------
CASES: dict = {}


def case(fn):
    CASES[fn.__name__] = fn
    return fn


def _moving_square(key="a"):
    a = P.Square(side_length=1.0).move_to([1.0, 0.5, 0.0])
    a.node.key = key
    return a


@case
def follower_next_to(s):
    a, b = _moving_square(), P.Square(side_length=0.5)
    s.add(a, b)
    b.always.next_to(a, C.UP)
    return [a.animate(run_time=RUN).shift(2 * C.RIGHT)]


@case
def follower_move_to_and_align_to(s):
    a, b, c = _moving_square(), P.Dot(), P.Square(side_length=0.3)
    s.add(a, b, c)
    b.always.move_to(a)
    c.always.align_to(a, C.LEFT)
    return [a.animate(run_time=RUN).shift(C.DOWN + C.RIGHT).rotate(0.5)]


@case
def follower_of_a_turned_owner(s):
    """`.always` of a member of a turned group: the box read of a turned frame."""
    a = _moving_square()
    owner = P.VGroup(a, P.Circle(radius=0.3)).rotate(0.4)
    b = P.Square(side_length=0.3)
    s.add(owner, b)
    b.always.next_to(a, C.RIGHT)
    return [owner.animate(run_time=RUN).shift(C.UP)]


@case
def animate_turned_then_placed(s):
    """`.animate` placing a shape after turning it in one chain: the box of its turned
    points, through its world transform at the start."""
    a, b = _moving_square(), P.Circle(radius=0.4).move_to([-2.0, -1.0, 0.0])
    s.add(a, b)
    return [a.animate(run_time=RUN).rotate(0.5).next_to(b, C.UP)]


@case
def animate_put_start_and_end_on(s):
    """`.animate.put_start_and_end_on`: the line's ends where the animation starts."""
    line = P.Line([-1.0, 0.0, 0.0], [1.0, 0.5, 0.0])
    s.add(line)
    return [line.animate(run_time=RUN).put_start_and_end_on([0.0, -1.0, 0.0], [2.0, 1.0, 0.0])]


@case
def redrawn_line(s):
    """`always_redraw(lambda: Line(a.get_center(), b.get_center()))`, in the form the SDK
    takes it: a line whose ends read the two shapes."""
    a, b = _moving_square(), P.Circle(radius=0.4).move_to([-2.0, -1.0, 0.0])
    s.add(a, b, P.Line(a.live.get_center(), b.live.get_center()))
    return [a.animate(run_time=RUN).shift(2 * C.RIGHT), b.animate(run_time=RUN).shift(C.UP)]


@case
def plot_reads(s):
    """`c2p` of a tracker's value, a graph, a dot placed back through `p2c`."""
    t = P.ValueTracker(0.0)
    ax = P.Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    graph = ax.plot(lambda x: 0.2 * x * x - 1.0)
    dot = P.Dot(ax.c2p(t.get_value(), 0.2 * t.get_value() ** 2 - 1.0))
    a = _moving_square()
    back = P.Dot(ax.c2p(ax.p2c(a.live.get_center())[0], 0.0))
    s.add(ax, graph, dot, a, back)
    return [t.animate(run_time=RUN).set_value(3.0), a.animate(run_time=RUN).shift(C.RIGHT)]


@case
def moving_region(s):
    t = P.ValueTracker(1.0)
    ax = P.Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    graph = ax.plot(lambda x: 0.3 * x)
    area = ax.get_area(graph, x_range=(0.0, t.get_value()))
    label = P.Square(side_length=0.2)
    s.add(ax, graph, area, label)
    label.always.next_to(area, C.UP)
    return [t.animate(run_time=RUN).set_value(3.0)]


@case
def replacement_transform(s):
    a, b = _moving_square(), P.Circle(radius=0.6).move_to([-1.0, 0.0, 0.0])
    s.add(a)
    return [P.ReplacementTransform(a, b, run_time=RUN)]


@case
def transform_into_more_members(s):
    """A shape into a shape with a member of its own: the extra member morphs out of a
    point at the source's centre (`morphing.py`'s point of a leaf, a box read of it)."""
    a = _moving_square()
    dst = P.Square(side_length=0.8).move_to([-1.0, 0.5, 0.0])
    dst.add(P.Circle(radius=0.2).move_to([-1.0, 0.5, 0.0]))
    s.add(a)
    return [P.ReplacementTransform(a, dst, run_time=RUN)]


@case
def transform_matching_shapes(s):
    src = P.VGroup(P.Square(side_length=0.5).move_to([-1.0, 0.0, 0.0]), P.Circle(radius=0.3))
    dst = P.VGroup(P.Circle(radius=0.3).move_to([1.0, 1.0, 0.0]), P.Square(side_length=0.5).move_to([2.0, 0.0, 0.0]))
    s.add(src)
    return [P.TransformMatchingShapes(src, dst, run_time=RUN)]


@case
def fade_transform(s):
    a, b = _moving_square(), P.Circle(radius=0.6).move_to([-1.0, 0.0, 0.0])
    s.add(a)
    return [P.FadeTransform(a, b, run_time=RUN)]


@case
def spiral_in(s):
    shapes = P.VGroup(P.Square(side_length=0.5).move_to([1.0, 0.0, 0.0]), P.Circle(radius=0.3))
    return [P.SpiralIn(shapes, run_time=RUN)]


@case
def grow_arrow(s):
    return [P.GrowArrow(P.Arrow([-1.0, -1.0, 0.0], [1.5, 0.5, 0.0]), run_time=RUN)]


@case
def move_along_path(s):
    path = P.Circle(radius=1.5).shift(0.5 * C.RIGHT)
    d = P.Dot()
    s.add(path, d)
    return [P.MoveAlongPath(d, path, run_time=RUN), path.animate(run_time=RUN).shift(C.UP)]


@case
def warp_reading_depth(s):
    a = _moving_square()
    s.add(a)
    return [P.ApplyPointwiseFunction(lambda p: np.array([p[0] + 0.2 * p[1] + 0.1 * p[2], p[1], p[2]]), a,
                                     run_time=RUN)]


@case
def member_scaled_in_a_turned_owner(s):
    """`.animate` scaling a member drawn inside a turned owner's node (an axis of turned
    axes): the frame it is drawn in, read from the member's world transform."""
    ax = P.Axes(x_range=(-1, 3, 1), y_range=(-1, 2, 1), x_length=4, y_length=3).rotate(0.4)
    s.add(ax)
    return [ax.x_axis.animate(run_time=RUN).scale(1.5).shift(0.5 * C.RIGHT)]


# Which read sites each case reaches (function names, file relative to `palladion/`): the
# audit's file:line table rests on these.
SITES = {
    "mobject/animate.py:_box": "follower_next_to",
    "mobject/animate.py:_turned_box": "animate_turned_then_placed",
    "mobject/animate.py:_scene_groups": "animate_put_start_and_end_on",
    "morph/morphing.py:_end_node": "transform_into_more_members",
    "animation/creation.py:_center_of_mass": "spiral_in",
    "animation/growing.py:_start_of": "grow_arrow",
    "animation/movement.py:_path_point": "move_along_path",
    "animation/_warp.py:depth": "warp_reading_depth",
    "mobject/lowering.py:_world_linear": "member_scaled_in_a_turned_owner",
    "mobject/lowering.py:frame_t": "member_scaled_in_a_turned_owner",
}


# -- building and comparing ---------------------------------------------------------------
_ROOT = Path(P.__file__).resolve().parent


def _traced(monkeypatch) -> set:
    """Records the SDK function (outside `core/`) that calls each World or box read."""
    hit: set = set()
    for name in ("read_world", "read_box"):
        orig = getattr(Node, name)

        def wrapped(self, *a, _orig=orig, **k):
            f = sys._getframe(1)
            while f is not None and Path(f.f_code.co_filename).resolve().parent.name == "core":
                f = f.f_back
            if f is not None:
                p = Path(f.f_code.co_filename).resolve()
                if _ROOT in p.parents:  # the function and every one it is nested in (a genexpr's)
                    for part in f.f_code.co_qualname.split("."):
                        hit.add(f"{p.relative_to(_ROOT)}:{part}")
            return _orig(self, *a, **k)

        monkeypatch.setattr(Node, name, wrapped)
    return hit


def scene_of(name: str, camera: bool):
    s = TL.Scene(fps=FPS)
    carrier = P.Square(side_length=0.1).move_to([-3.0, -2.0, 0.0])
    s.add(carrier)
    items = CASES[name](s)
    if camera:
        V.set_frame(s, center=(0.5, -0.25), height=6.0)
        items = [*items, Frame(s, carrier, center=(1.0, 0.5), height=4.0)]
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), TL.Parallel(*items), TL.Wait(1 / FPS))
    return s


def _run(pld_ir, s, name: str) -> list:
    wire, pkg = pld_ir.tmp / f"{name}.wire", pld_ir.tmp / f"{name}.pldn"
    wire.write_bytes(s.to_wire())
    built = subprocess.run([pld_ir.exe, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    return _frames(pld_ir, pkg)


def _frames(pld_ir, pkg: Path) -> list:
    """Each frame's overlay draws of the built package `pkg`."""
    n = len(subprocess.run([pld_ir.exe, "evaluate", str(pkg)], capture_output=True, text=True,
                           check=True).stdout.splitlines())
    out = []
    for k in range(n):
        snap = json.loads(subprocess.run([pld_ir.exe, "snapshot", str(pkg), "--frame", str(k)], capture_output=True,
                                         text=True, check=True).stdout)
        out.append([d for st in snap["overlay"]["steps"] for d in st.get("draws", [])])
    return out


def _f32s(m: dict) -> np.ndarray:
    return np.array([np.frombuffer(bytes.fromhex(x[4:]), ">f4")[0] for x in m["m"]], dtype=np.float64)


def _points(g: dict) -> np.ndarray:
    return np.array([[_f32(q["x"]), _f32(q["y"])] for q in g["value"]["points"]])


def _f32(h: str) -> float:
    return float(np.frombuffer(bytes.fromhex(h[4:]), ">f4")[0])


def _same_geometry(p: dict, f: dict, k: int) -> None:
    """A path by its hash is the same path; a path evaluated for the frame (inline) the
    same points to rounding (a morph's bake composes its endpoints' transforms through
    the group), except a curve the engine samples finer on a zoomed screen, which is the
    same curve: its ends and its box."""
    if "points" not in p.get("value", {}) or p == f:
        assert p == f, k
        return
    a, b = _points(p), _points(f)
    assert p["value"]["verbs"] == f["value"]["verbs"] or len(a) != len(b), k
    if len(a) == len(b):
        np.testing.assert_allclose(b, a, atol=1e-6, err_msg=f"frame {k}")
    else:  # resampled
        for x, y in ((a[0], b[0]), (a[-1], b[-1]), (a.min(0), b.min(0)), (a.max(0), b.max(0))):
            np.testing.assert_allclose(y, x, atol=1e-4, err_msg=f"frame {k}")


def _same_drawing(plain: list, framed: list) -> None:
    """Each frame's draws, the camera's in the group's coordinates (`scene_map`), equal the
    plain scene's in the scene's (`transform`); stroke widths one zoom per frame."""
    assert len(plain) == len(framed)
    moved = False
    for k, (ps, fs) in enumerate(zip(plain, framed, strict=True)):
        assert len(ps) == len(fs), k
        ratios = set()
        for p, f in zip(ps, fs, strict=True):
            for field in ("paint", "opacity", "fill_rule"):
                assert p.get(field) == f.get(field), (k, field)
            _same_geometry(p["geometry"], f["geometry"], k)
            assert "scene_map" in f and "scene_map" not in p
            np.testing.assert_allclose(_f32s(f["scene_map"]), _f32s(p["transform"]), rtol=1e-6, atol=1e-6,
                                       err_msg=f"frame {k}")
            moved = moved or not np.allclose(_f32s(f["transform"]), _f32s(p["transform"]))
            if "stroke" in p:
                w0, w1 = (_f32(d["stroke"]["width"]) for d in (p, f))
                ratios.add(round(w1 / w0, 5))
        assert len(ratios) <= 1, (k, ratios)
    assert moved  # the camera does move the picture


@pytest.mark.parametrize("name", sorted(CASES))
def test_under_a_moved_camera_each_emitter_builds_and_draws_in_the_group_what_it_draws_without(
        pld_ir, monkeypatch, name) -> None:
    hit = _traced(monkeypatch)
    framed_scene = scene_of(name, camera=True)
    plain = _run(pld_ir, scene_of(name, camera=False), "plain")
    framed = _run(pld_ir, framed_scene, "framed")
    _same_drawing(plain, framed)
    for site, owner in SITES.items():
        if owner == name:
            assert site in hit, (site, sorted(hit))


@pytest.fixture(scope="module")
def daemon():
    """This module's own daemon (its runtime directory) and the typesetting tool, for a
    typeset scene built as a script builds it."""
    import os
    import shutil

    from palladion.client import Client, default_daemon
    from palladion.tex.structure import typeset_tool

    tool = typeset_tool()
    if tool is None or not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond or pld-typeset-corpus: build the release preset")
        pytest.skip("no palladiond or pld-typeset-corpus (build the release preset)")
    rt = Path("/tmp") / f"pldrt-v3-camera-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    with pytest.MonkeyPatch.context() as mp:
        mp.setenv("PALLADION_RUNTIME_DIR", str(rt))
        try:
            yield tool
        finally:
            Client().stop(wait=10)
            shutil.rmtree(rt, ignore_errors=True)


def _typeset(s):
    """An equation morphed into another (glyphs into glyphs), and a text kept beside a
    moving square."""
    a = _moving_square()
    eq = P.MathTex("a^2", "+", "b^2").move_to([-1.0, 1.0, 0.0])
    label = P.Text("hi")
    s.add(a, eq, label)
    label.always.next_to(a, C.UP)
    return [a.animate(run_time=RUN).shift(C.RIGHT), P.ReplacementTransform(eq, P.MathTex("c^2"), run_time=RUN)]


def test_under_a_moved_camera_typeset_morphs_and_followers_build_and_draw_as_without(pld_ir, daemon,
                                                                                      tmp_path) -> None:
    """Built as a script builds it (its glyphs measured by the typesetting tool, the package
    written by the daemon, whose check is `V1`'s too)."""
    from palladion import runner
    from palladion.mobject import using_measure_provider
    from palladion.tex.structure import TypesetToolProvider

    CASES["typeset"] = _typeset
    try:
        frames = []
        for camera in (False, True):
            with using_measure_provider(TypesetToolProvider(daemon)):
                s = scene_of("typeset", camera)
                out = tmp_path / f"out{int(camera)}"
                status = runner.run(s, ["--build", "--out", str(out)], script=tmp_path / "cell.py")
                assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
            frames.append(_frames(pld_ir, out / "cell.pldn"))
    finally:
        del CASES["typeset"]
    _same_drawing(*frames)


def test_the_engine_refuses_an_unframed_read_of_camera_content(pld_ir, monkeypatch) -> None:
    """Without the group's framing pass the same package is refused (rule a): the build's
    validator is live, and the pass is what satisfies it."""
    monkeypatch.setattr(V, "_choose_frames", lambda root, g: None)
    built = pld_ir.build(scene_of("follower_next_to", camera=True), "unframed")
    assert built.returncode != 0 and "unframed, in world coordinates, under the view group" in built.stderr


# -- layout under the camera: V8's Head 2 --------------------------------------------------
@pytest.mark.xfail(strict=True, reason="V8's Head 2: layout containers and their items under the view group (V1 rules "
                                       "c and d refuse them until then; the SDK adds no refusal)")
@pytest.mark.parametrize("kind", ["Flex", "Grid"])
def test_a_layout_container_under_a_moved_camera_builds(pld_ir, kind) -> None:
    s = TL.Scene(fps=FPS)
    items = (P.Square(side_length=0.5), P.Circle(radius=0.3))
    box = P.Flex(*items, gap=0.2) if kind == "Flex" else P.Grid(*items, columns=2)
    s.add(box)
    V.set_frame(s, center=(0.5, 0.0), height=6.0)
    s.timeline = TL.Wait(0.5)
    built = pld_ir.build(s, "layout")
    assert built.returncode == 0, built.stderr


# -- the view group's transform: scale and translation only --------------------------------
def _view_and_root(m) -> list[int]:
    return [0, m.types.index(V.VIEW_TYPE)]


@pytest.mark.parametrize("how", ["set_frame", "center", "height", "both", "set_then_animated", "handle"])
def test_no_sdk_path_writes_rotation_or_angle_on_the_view_group_or_a_node_that_holds_it(how) -> None:
    """Every SDK path that writes the 2D camera's view group or the scene's root (the one
    node that holds it) writes `scale` and `translation` only: no `Rotation`, no `Angle`,
    in a base value or a clip, in the emitted package; a turn written on the group through
    a handle (`Mobject(view_group(s)).rotate(...)`) is refused before the wire. Checked on
    the package, so a later writer that adds a channel fails here (`V1`'s rule f refuses any Rotation but the
    constant identity on them; an Angle turn of the frame is `V7`'s to refuse, at
    `camera.frame.rotate`).

    Why no turn is carried: the pinned Manim (CE 0.20.1) never turns the picture when its
    camera frame is rotated. `MovingCamera`'s `frame_width`/`frame_height`
    (manim/camera/moving_camera.py:62-92) are the rotated frame's bounding box, and
    `Camera.get_cairo_context` (manim/camera/camera.py:623-632) builds an axis-aligned
    matrix from that width, height and centre, so a rotation of the frame becomes an uneven
    stretch of the view and nothing turns."""
    from palladion.ir.schema_fb import PropertyId

    from .wiremodel import Model

    s = TL.Scene(fps=FPS)
    a = _moving_square()
    s.add(a)
    item: object = TL.Wait(RUN)
    if how in ("set_frame", "set_then_animated", "handle"):
        V.set_frame(s, center=(0.5, -0.25), height=6.0)
    if how == "handle":
        from palladion.mobject import Mobject

        Mobject(V.view_group(s)).rotate(0.4, axis=C.RIGHT, about_point=C.ORIGIN)
        s.timeline = TL.Wait(RUN)
        with pytest.raises(NotImplementedError, match="the 2D camera"):
            s.to_wire()
        return
    if how not in ("set_frame", "handle"):
        to = {"center": {"center": (1.0, 0.5)}, "height": {"height": 4.0},
              "both": {"center": (1.0, 0.5), "height": 4.0}, "set_then_animated": {"center": (2.0, 0.0)}}[how]
        item = Frame(s, a, **to)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), item, TL.Wait(1 / FPS))
    m = Model(s.to_wire())
    for node in _view_and_root(m):
        written = {pid for (n, pid) in m.base if n == node} | {pid for (n, pid) in m.tracks if n == node}
        assert PropertyId.Rotation not in written and PropertyId.Angle not in written, (node, written)
    view = _view_and_root(m)[1]
    assert {pid for (n, pid) in m.tracks if n == view} <= {PropertyId.Scale, PropertyId.Translation}
    assert {pid for (n, pid) in m.base if n == view} <= {PropertyId.Scale, PropertyId.Translation,
                                                         PropertyId.StrokeScale}
    assert not any(n == 0 for (n, _) in m.base) and not any(n == 0 for (n, _) in m.tracks)
