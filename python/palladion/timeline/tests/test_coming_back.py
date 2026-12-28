"""Coming back to how a thing was: `saved = m.copy()` after a play, then `Transform(m,
saved)` (Manim's `save_state` and `Restore`), for shapes, texts, groups, a thing that
follows a value, and the camera's frame, whose reads answer as the plays so far leave it."""

from __future__ import annotations

import json
import subprocess

import numpy as np
import pytest

import palladion as pld
from palladion import runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider

FPS = 30


@pytest.fixture
def engine(built):  # noqa: F811
    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        yield pld_ir


def pictures(pld_ir, tmp_path, s) -> list:
    """What each frame draws: each path's box in the picture, its paint and its opacity."""
    out = tmp_path / "out"
    assert runner.run(s, ["--build", "--out", str(out)], script=tmp_path / "x.py") == runner.EXIT_OK
    package = out / "x.pldn"
    paths = {h.hex(): data for h, data in container.read(package.read_bytes()).resources}
    lines = subprocess.run([pld_ir, "evaluate", str(package)], capture_output=True, text=True, check=True).stdout

    def hexes(v):
        return [float.fromhex(x) for x in v]

    def drawn(n):
        g = n["geometry"]
        p = np.reshape(hexes(g["points"]), (-1, 2)) if g["kind"] == "Path" else \
            fb.PathData.GetRootAs(paths[g["resource"]], 0).PointsAsNumpy().reshape(-1, 2)
        w = np.reshape(hexes(n["world"]), (4, 4)).T
        p = p @ w[:2, :2].T + w[:2, 3]
        q, o = {k: hexes(v) for k, v in n["properties"].items()}, float.fromhex(n["opacity"])
        return [*p.min(0), *p.max(0), *q["fill_color"], q["fill_opacity"][0] * o, *q["stroke_color"],
                q["stroke_opacity"][0] * o]

    return [sorted(np.round(drawn(n), 4).tolist() for n in json.loads(line)["nodes"].values()
                   if n["visible"] and float.fromhex(n["opacity"]) and n["geometry"]["kind"] in ("Path", "PathResource"))
            for line in lines.splitlines()]


def same(a, b) -> None:
    np.testing.assert_allclose(a, b, rtol=0, atol=2e-3)


THINGS = {
    "a shape": lambda: pld.Square(color=pld.BLUE, fill_opacity=.5),
    "a text whose letters differ in colour": lambda: pld.Text("abc"),
    "an equation": lambda: pld.MathTex("a", "+", "b"),
    "a group": lambda: pld.VGroup(pld.Square(), pld.Text("ab").shift(2 * pld.UP), pld.Circle().shift(3 * pld.RIGHT)),
    "a number": lambda: pld.DecimalNumber(1.5),
}


@pytest.mark.parametrize("thing", THINGS)
def test_a_thing_comes_back_to_its_copy(engine, tmp_path, thing) -> None:
    """To where a play had left it, not to where it was authored, and again from the same copy."""
    s, m = pld.Scene(fps=FPS), THINGS[thing]()
    s.add(m)
    s.play(m.animate.shift(2 * pld.LEFT).scale(.8).set_color(pld.GREEN))
    if thing != "a shape":
        s.play(m[0].animate.set_color(pld.YELLOW))
    s.wait(.5)
    kept = 30 * (2 if thing != "a shape" else 1) + 5
    saved = m.copy()
    s.play(m.animate.shift(2 * pld.UP).set_color(pld.RED))
    s.play(pld.Transform(m, saved))
    s.play(m.animate.scale(.5))
    s.play(pld.Transform(m, saved))
    s.wait(.5)
    films = pictures(engine, tmp_path, s)
    same(films[kept + 10 + 60], films[kept])
    same(films[-1], films[kept])
    assert not np.allclose(films[kept + 10 + 29], films[kept], atol=.1)


def test_a_thing_that_follows_a_value_comes_back_as_its_copy(engine, tmp_path) -> None:
    s, v = pld.Scene(fps=FPS), pld.ValueTracker(0)
    m = pld.Dot([v.get_value(), 0, 0], color=pld.BLUE)
    s.add(m)
    s.wait(.5)
    saved = m.copy()
    s.play(m.animate.set_color(pld.RED).scale(3))
    s.play(pld.ReplacementTransform(m, saved))
    s.wait(.5)
    s.play(v.animate.set_value(2))
    s.wait(.5)
    films = pictures(engine, tmp_path, s)
    same(films[80], films[0])
    same(np.subtract(films[-1], films[0])[0][:4], [2, 0, 2, 0])  # it follows still


# -- the camera's frame -------------------------------------------------------------------------------
def test_the_frames_reads_are_as_the_plays_leave_it() -> None:
    s = pld.Scene(fps=FPS)
    frame = s.camera.frame
    assert frame.width == pytest.approx(128 / 9)
    s.play(frame.animate.set(width=8).move_to(pld.LEFT))
    assert (frame.width, *frame.get_center()) == pytest.approx((8, -1, 0, 0))
    s.play(frame.animate.scale(.5).shift(pld.UP))
    assert (frame.width, *frame.get_center()) == pytest.approx((4, -1, 1, 0))
    s.play(frame.animate(rate_func=pld.there_and_back).scale(.5))
    assert (frame.width, *s.camera.frame_center) == pytest.approx((4, -1, 1, 0))
    s.play(pld.Parallel(frame.animate.set(width=6).at(1), pld.Wait(3), frame.animate.set(width=7).at(3)))
    assert frame.width == pytest.approx(7)
    s.play(pld.Parallel(frame.animate.set(width=5).at(3), pld.Wait(3), frame.animate.scale(2).at(1)))
    assert frame.width == pytest.approx(5)  # in time, not as listed


@pytest.mark.parametrize("how", ["values", "copy"])
def test_the_frame_comes_back(engine, tmp_path, how) -> None:
    s = pld.Scene(fps=FPS)
    s.add(pld.Square())
    frame = s.camera.frame
    s.play(frame.animate.set(width=8).move_to(pld.LEFT))
    s.wait(.5)
    if how == "values":
        c, h = frame.get_center(), frame.height
        s.play(frame.animate.set(width=5).move_to(pld.UP))
        s.play(frame.animate.move_to(c).set(height=h))
    else:
        saved = frame.copy()
        s.play(frame.animate.set(width=5).move_to(pld.UP))
        s.play(pld.Transform(frame, saved, run_time=1))
        assert repr(saved) == "camera.frame.copy()" and (saved.width, frame.width) == pytest.approx((8, 8))
    s.wait(.5)
    films = pictures(engine, tmp_path, s)
    same(films[-1], films[40])
    assert not np.allclose(films[74], films[40], atol=.1)


def test_a_camera_cut_is_the_end_of_the_same_move(engine, tmp_path) -> None:
    """A move in no time, also from a place and a size the camera has only then."""
    ends = []
    for name, t in (("cut", 0), ("move", .5)):
        s = pld.Scene(fps=FPS)
        s.add(pld.Square())
        frame = s.camera.frame
        s.play(frame.animate(run_time=.5).set(width=12).move_to(pld.LEFT))
        s.play(frame.animate(run_time=t).scale(.5).shift(pld.UP))
        s.wait(.5)
        (tmp_path / name).mkdir()
        ends.append(pictures(engine, tmp_path / name, s))
    same(ends[0][-1], ends[1][-1])
    same(ends[0][16], ends[0][-1])


def test_a_frame_stated_after_a_play_is_a_cut_at_that_line(engine, tmp_path) -> None:
    ends = []
    for name in ("line", "play"):
        s = pld.Scene(fps=FPS)
        s.add(pld.Square())
        frame = s.camera.frame
        frame.set(width=10)
        s.play(frame.animate(run_time=.5).set(width=8))
        if name == "line":
            frame.move_to(pld.UP).scale(2)
            frame.shift(pld.RIGHT).set_x(3)
            frame.width = 12
        else:
            s.play(frame.animate(run_time=0).move_to((3, 1, 0)).set(width=12))
        np.testing.assert_allclose([*frame.get_center(), frame.width], [3, 1, 0, 12])
        s.wait(.5)
        (tmp_path / name).mkdir()
        ends.append(pictures(engine, tmp_path / name, s))
    for one, other in zip(*ends, strict=True):
        same(one, other)
    with pytest.raises(AssertionError):
        same(ends[0][0], ends[0][-1])


def test_a_frame_begins_to_follow_after_a_play_and_comes_back(engine, tmp_path) -> None:
    s = pld.Scene(fps=FPS)
    x, v = pld.Square(), pld.ValueTracker(1)
    s.add(x)
    s.wait(.5)
    home = s.camera.frame.copy()
    s.camera.frame.add_updater(lambda m: m.move_to(x).set(height=8 / v.get_value()))
    s.play(x.animate.shift(pld.RIGHT), v.animate.set_value(2))
    s.play(s.camera.frame.animate.shift(pld.UP))  # beside x now, and as large as v says
    assert not isinstance(s.camera.frame.height, float) and not isinstance(s.camera.frame.get_y(), float)
    s.play(pld.Transform(s.camera.frame, home))
    s.wait(.1)
    assert (list(s.camera.frame.get_center()[:2]), s.camera.frame.height) == ([0, 0], 8)
    first, *_, last = pictures(engine, tmp_path, s)
    assert first != last


def test_a_frame_whose_place_is_not_known_refuses_its_reads() -> None:
    s, v = pld.Scene(fps=FPS), pld.ValueTracker(0)
    frame = s.camera.frame
    s.play(frame.animate(rate_func=lambda t: t * v.get_value()).shift(pld.UP))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN.*Write the centre and the size wanted"):
        frame.get_center()
