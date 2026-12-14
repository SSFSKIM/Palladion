"""`scene.camera.frame` (C3 V7, M3; `plot/camera.py`): Manim's names over the camera's content
group (`timeline/view.py`). Each call reaches the group's stated value, a clip or a read as
`view.py`'s own calls do (the same wire); the refusals fire at the author's line, and each
remedy, applied as worded, builds."""

from __future__ import annotations

import struct

import numpy as np
import pytest

from palladion import mobject as M
from palladion import rate as R
from palladion import timeline as TL
from palladion.compat.idioms import IdiomError
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import ValueTracker
from palladion.plot.camera import CameraFrame, FrameAnimation, camera_of
from palladion.theme import constants as C
from palladion.timeline import view as V
from palladion.timeline.animation import Animation

W, H = 128 / 9, 8.0


def square(side=1.0, at=(0.0, 0.0), key="sq") -> M.VMobject:
    x, y = at
    m = M.VMobject().set_points_as_corners(
        [[x, y, 0], [x + side, y, 0], [x + side, y + side, 0], [x, y + side, 0], [x, y, 0]])
    m.node.key = key
    return m


def scene(*, before=None, items=None) -> TL.Scene:
    """A scene holding a square; `before(s)` runs before the timeline, `items(s)` gives the
    timeline's items, played in sequence after a short wait."""
    s = TL.Scene(fps=10)
    s.add(square())
    if before is not None:
        before(s)
    its = items(s) if items is not None else []
    s.timeline = TL.Sequential(TL.Wait(0.1), *its, TL.Wait(0.1))
    return s


class _Direct(Animation):
    """`view.frame_changes` played directly: what `frame.animate` must equal (named as it is,
    since the wire records an animation's class name)."""

    def __init__(self, s, run_time=1.0, rate_func=R.smooth, **to):
        super().__init__(run_time=run_time, rate_func=rate_func)
        self.s, self.to = s, to

    def changes(self):
        return V.frame_changes(self.s, rate=self.rate_func, **self.to)


Frame = type("FrameAnimation", (_Direct,), {})


# -- the handle ------------------------------------------------------------------------------
def test_scene_camera_is_one_handle() -> None:
    s = TL.Scene()
    assert s.camera is s.camera and s.camera is camera_of(s)
    assert isinstance(s.camera.frame, CameraFrame)


def test_reads_are_the_frame_before_the_timeline() -> None:
    s = TL.Scene()
    f = s.camera.frame
    assert (f.width, f.height) == (W, H) and list(f.get_center()) == [0.0, 0.0, 0.0]
    f.move_to((1, -0.5, 0)).set(height=6)
    assert V.frame_of(s) == ((1.0, -0.5), 6.0)
    assert (f.height, f.width, f.get_x(), f.get_y()) == (6.0, 6.0 * W / H, 1.0, -0.5)
    assert (s.camera.frame_height, s.camera.frame_width) == (f.height, f.width)


STATED = [  # each call, and the set_frame it is
    (lambda s: s.camera.frame.move_to((2, 1, 0)), {"center": (2.0, 1.0)}),
    (lambda s: s.camera.frame.shift(C.RIGHT, C.UP), {"center": (1.0, 1.0)}),
    (lambda s: s.camera.frame.set(width=W / 2), {}),
    (lambda s: s.camera.frame.set_width(W / 4), {}),
    (lambda s: s.camera.frame.scale_to_fit_height(2), {}),
    (lambda s: s.camera.frame.scale(0.5), {}),
    (lambda s: s.camera.frame.scale(0.5, about_point=(2, 0, 0)), {"center": (1.0, 0.0)}),
    (lambda s: s.camera.frame.set(width=3, height=2), {}),  # Manim applies both in order: the last decides
]
HEIGHTS = [8.0, 8.0, 4.0, 2.0, 2.0, 4.0, 4.0, 2.0]


@pytest.fixture
def one_site(monkeypatch):
    """Every author's line read in this file's frames is the test runner's (`expr.call_site`
    passes them): two scenes built by different lines here record the same sites."""
    import palladion.expr as E

    real = E._internal
    monkeypatch.setattr(E, "_internal", lambda filename: real(filename) or filename == __file__)


@pytest.mark.parametrize("case", range(len(STATED)))
def test_stated_values_are_set_frame(case, one_site) -> None:
    ours, kw = STATED[case]
    s = TL.Scene()
    ours(s)
    c, h = V.frame_of(s)
    assert c == kw.get("center", (0.0, 0.0)) and h == pytest.approx(HEIGHTS[case], rel=1e-15)
    assert _built(ours) == _built(lambda s: V.set_frame(s, height=h, **kw))


def _built(edit) -> bytes:
    """The wire of a scene holding a square, `edit(scene)` made from one line (the wire
    records the author's line of what the camera's calls write)."""
    s = TL.Scene(fps=10)
    s.add(square())
    edit(s)
    return s.to_wire()


def test_a_frame_that_follows_a_value() -> None:
    t = ValueTracker(0.5)
    s = scene(before=lambda s: s.camera.frame.move_to((t.value, 0.0)).set(height=4),
              items=lambda s: [t.animate(run_time=1).set_value(2.0)])
    assert "translation" in V._moved(V.view_group(s))
    s.to_wire()


# -- the animation ---------------------------------------------------------------------------
ANIMATED = [
    (lambda s: s.camera.frame.animate(run_time=1.5).set(width=W / 2).move_to((1, 0.5, 0)), lambda s: Frame(s, run_time=1.5, height=4.0, center=(1.0, 0.5))),
    (lambda s: s.camera.frame.animate(run_time=1.5).move_to((1, 0.5, 0)).set(height=4), lambda s: Frame(s, run_time=1.5, height=4.0, center=(1.0, 0.5))),
    (lambda s: s.camera.frame.animate(run_time=1.5).set_height(2), lambda s: Frame(s, run_time=1.5, height=2.0)),
    (lambda s: s.camera.frame.animate(run_time=1.5, rate_func=R.linear).scale_to_fit_width(W / 8), lambda s: Frame(s, run_time=1.5, rate_func=R.linear, height=1.0)),
]


@pytest.mark.parametrize("case", range(len(ANIMATED)))
def test_animate_is_frame_changes(case, one_site) -> None:
    """The two write the same wire on the tree's presence. On the default (C3 AD17 stage C) the
    scene-list model decides the scene of `Frame` and stops on the camera's `.animate`
    (`FrameAnimation`, a class no recorded case plays), so their presence is drawn by the two
    arms and their wires differ: `test_animate_draws_as_frame_changes` holds the default's
    frames equal."""
    from palladion.timeline.listpresence import TREE

    ours, theirs = ANIMATED[case]
    assert scene(items=lambda s: [ours(s)])._to_wire(TREE) == scene(items=lambda s: [theirs(s)])._to_wire(TREE)


@pytest.mark.parametrize("case", range(len(ANIMATED)))
def test_animate_draws_as_frame_changes(case, one_site, pld_ir_build) -> None:
    """On the default writer (C3 AD17 stage C) the frame's `.animate` and the stated frame
    changes, each built by the engine, draw the same at every frame (`pld-ir keys`), at one
    shutter step and at eight, so a difference of rate or interpolation inside a frame shows."""
    ours, theirs = ANIMATED[case]
    got = []
    for make in (ours, theirs):
        built = pld_ir_build(scene(items=lambda s, make=make: [make(s)]))
        assert built.returncode == 0, built.stderr
        got.append({n: pld_ir_build.keys(steps=n) for n in (1, 8)})
    for n in (1, 8):
        assert got[0][n] == got[1][n] and len(got[0][n]) > 1, f"at {n} steps"


# The pinned Manim (0.20.1), a frame moved to (1, -0.5) at height 6, then the chain played
# (`~/.local/share/palladion-c3/v7/m3/work/manim/chains.py`): its end centre and height.
MANIM_CHAINS = {
    "scale(0.5).shift(RIGHT)": (lambda a: a.scale(0.5).shift(C.RIGHT), (2.0, -0.5), 3.0),
    "shift(RIGHT).scale(0.5)": (lambda a: a.shift(C.RIGHT).scale(0.5), (2.0, -0.5), 3.0),
    "set(width=3).scale(2)": (lambda a: a.set(width=3).scale(2), (1.0, -0.5), 3.375),
    "scale(2).set(width=3)": (lambda a: a.scale(2).set(width=3), (1.0, -0.5), 1.6875),
    "move_to((2,1)).shift(UP)": (lambda a: a.move_to((2, 1, 0)).shift(C.UP), (2.0, 2.0), 6.0),
    "shift(UP).move_to((2,1))": (lambda a: a.shift(C.UP).move_to((2, 1, 0)), (2.0, 1.0), 6.0),
    "scale(0.28).move_to((0,2.7))": (lambda a: a.scale(0.28).move_to((0, 2.7, 0)), (0.0, 2.7), 1.68),
    "set(width=3, height=2)": (lambda a: a.set(width=3, height=2), (1.0, -0.5), 2.0),
}


@pytest.mark.parametrize("name", sorted(MANIM_CHAINS))
def test_a_chain_ends_where_manims_does(name) -> None:
    """The chain's reduction, applied to the start (1, -0.5) at height 6, ends at the pinned
    Manim's frame."""
    chain, center, height = MANIM_CHAINS[name]
    s = TL.Scene()
    a = chain(s.camera.frame.animate)
    c0, h0 = (1.0, -0.5), 6.0
    kind, v = a._height if a._height is not None else ("factor", 1.0)
    h = v if kind == "height" else v * h0
    kind, v = a._center if a._center is not None else ("by", (0.0, 0.0))
    c = v if kind == "center" else (c0[0] + v[0], c0[1] + v[1])
    assert c == pytest.approx(center, abs=1e-9) and h == pytest.approx(height, abs=1e-9)


def test_relative_chain_builds() -> None:
    scene(items=lambda s: [s.camera.frame.animate(run_time=1).scale(0.5).shift(C.RIGHT)]).to_wire()


def test_s14_p14solve_camera_calls_build() -> None:
    """amc10-u2c08-functions-graphs S14_P14Solve's camera, through the names: `frame =
    self.camera.frame`, then `frame.animate.scale(0.28).move_to(ax.c2p(0, 2.7))` over 1.6 s,
    a wait of 1 s, and `frame.animate.scale(1 / 0.28).move_to(ORIGIN)` over 1.4 s."""
    from palladion.plot import Axes

    s = TL.Scene(fps=30)
    ax = Axes(x_range=(-6, 6, 1), y_range=(-6, 6, 1), x_length=5.5, y_length=5.5).shift(2.5 * C.LEFT)
    s.add(ax)
    frame = s.camera.frame
    s.timeline = TL.Sequential(
        frame.animate(run_time=1.6).scale(0.28).move_to(ax.c2p(0, 2.7)),
        TL.Wait(1.0),
        frame.animate(run_time=1.4).scale(1 / 0.28).move_to(C.ORIGIN))
    s.to_wire()


def test_animate_refuses_what_is_not_a_centre_or_a_size() -> None:
    a = TL.Scene().camera.frame.animate
    with pytest.raises(NotImplementedError, match="set_color.*move_to, shift, scale"):
        a.set_color("RED")
    with pytest.raises(NotImplementedError, match="about a point"):
        a.scale(0.5, about_point=(1, 0, 0))


# -- refusal 4: a turned frame ---------------------------------------------------------------
@pytest.mark.parametrize("axis", [C.OUT, C.RIGHT])
def test_rotate_is_refused_and_dropping_the_call_builds(axis) -> None:
    s = TL.Scene()
    f = s.camera.frame
    f.move_to((1, 0, 0))
    with pytest.raises(NotImplementedError, match=r"turn zooms the picture unevenly\. Drop the call$"):
        f.rotate(0.5, axis=axis)
    with pytest.raises(NotImplementedError, match=r"Drop the call$"):
        f.animate.rotate(0.5, axis=axis)
    # the remedy: the call dropped
    s.add(square())
    s.to_wire()
    assert V.view_group(s).stated_properties().keys() <= {"translation", "scale"}


def test_stretch_is_refused_and_its_remedy_builds() -> None:
    s = TL.Scene()
    with pytest.raises(NotImplementedError, match=r"write frame.set\(width=w\)$"):
        s.camera.frame.stretch_to_fit_width(3)
    with pytest.raises(NotImplementedError, match=r"write frame.set\(height=h\)$"):
        s.camera.frame_height = 3
    s.camera.frame.set(width=3)  # the remedy, w = 3
    s.add(square())
    s.to_wire()


# -- the frame's updater (refusal 5, a following camera) -------------------------------------
REFUSAL_5 = "follows a value that changes"


def _rod_charges(s, z):
    """ap2-u12c03 S10_RodCharges: the width from tracker z, the centre interpolated toward
    the rod by z."""
    from palladion.mobject.manim_math import interpolate

    cam = s.camera.frame
    s.add(cam)
    zw = 5.0
    cam.add_updater(lambda f: f.set_width(interpolate(W, zw, z.get_value()))
                    .move_to([0.0 + z.get_value() * 1.5, -0.5 * z.get_value(), 0]))


def _zoom_in(s, u):
    """regress-c416 S04_ZoomIn, written without its Python branch on a tracker:
    `scale_to_fit_width(view()[0]).move_to(view()[1])`."""
    frame = s.camera.frame

    def view():
        w = W * (1 - u.get_value()) + 2.0 * u.get_value()
        return w, [u.get_value() * 0.5, 0.0, 0.0]

    frame.add_updater(lambda m: m.scale_to_fit_width(view()[0]).move_to(view()[1]))
    s.add(frame)


def _zoom_rig(s, zt):
    """calcab-u4c04 S02_ZoomIn and S13_Payoff, `zoom_rig` in style.py: the width from tracker
    zt, the centre a fixed focus."""
    frame = s.camera.frame
    s.add(frame)
    focus = (1.0, 0.5, 0.0)

    def follow(m):
        m.set(width=W / zt.get_value()).move_to(focus)

    frame.add_updater(follow)


@pytest.mark.parametrize("pattern", [_rod_charges, _zoom_in, _zoom_rig])
def test_a_size_that_follows_a_value_is_refused_and_its_remedy_builds(pattern) -> None:
    t = ValueTracker(0.0)
    with pytest.raises(NotImplementedError, match=REFUSAL_5) as err:
        scene(before=lambda s: pattern(s, t))
    assert str(err.value) == (
        "camera.frame's width follows a value that changes, which a frame's size cannot. Animate the frame over the "
        "span in which the value changes: frame.animate.set(width=w), w the width the value reaches at the span's end.")
    # the remedy, as worded: the frame animated over the span in which the value changes (the
    # tracker's change), to the width the value reaches there (here 4)
    s = scene(items=lambda s: [TL.Parallel(t.animate(run_time=2).set_value(1.0),
                                           s.camera.frame.animate(run_time=2).set(width=4.0))])
    s.to_wire()


def test_a_centre_that_follows_a_value_is_a_following_camera() -> None:
    """ap1-u6c01 S07_NoLoss: `frame.add_updater(lambda m: m.move_to([car["x"], GY + 0.30, 0]))`,
    the car's x a value: the camera follows it (from the scene's start: a named difference)."""
    x = ValueTracker(-2.0)
    car = {"x": x.value}
    gy = -1.0
    s = scene(before=lambda s: s.camera.frame.add_updater(lambda m: m.move_to([car["x"], gy + 0.30, 0])),
              items=lambda s: [s.camera.frame.animate(run_time=1).set(height=8 * 0.34),
                               x.animate(run_time=2).set_value(3.0)])
    assert V._followed(V.view_group(s))
    s.to_wire()


# Pinned Manim (0.20.1, `MovingCameraScene`, 10 fps): `frame.add_updater(lambda m: m.move_to(dot))`
# and the frame added, a 0.2 square centred at (1.9, -0.1) shifted 2 right over 1 s (linear),
# then a 0.3 s wait (`~/.local/share/palladion-c3/v7/m3/work/manim/follow/follow_dot.py`): the
# frame's centre at each frame the camera captured, the dot's own, height 8 throughout.
MANIM_FOLLOWS_DOT = [(1.9 + 0.2 * k, -0.1) for k in range(11)]


def test_an_updater_moving_the_frame_to_a_mobject_follows_it_as_manims_does(pld_ir_build) -> None:
    """`m.move_to(dot)` in a frame updater is the dot's live centre: the camera follows the dot
    at every frame, as the pinned Manim's does (its updater runs after each frame's animation)."""
    s = TL.Scene(fps=10)
    s.add(square())  # (0, 0)..(1, 1), still
    dot = square(0.2, at=(1.8, -0.2), key="dot")
    s.add(dot)
    s.camera.frame.add_updater(lambda m: m.move_to(dot))
    s.timeline = TL.Sequential(dot.animate(run_time=1, rate_func=R.linear).shift(2 * C.RIGHT), TL.Wait(0.3))
    assert pld_ir_build(s).returncode == 0
    for k in range(14):
        cx, cy = MANIM_FOLLOWS_DOT[min(k, 10)]
        snap = pld_ir_build.snapshot_json(k)
        draws = [d for step in snap["overlay"]["steps"] for d in step["draws"]]
        moved = [tuple(struct.unpack(">f", bytes.fromhex(d["transform"]["m"][i].split(":")[1]))[0] for i in (4, 5))
                 for d in draws]
        # the still square is drawn at -centre, the dot (its shift 0.2 k) at its start's -1.9
        want = sorted([(-cx, -cy), (0.2 * min(k, 10) - cx, -cy)])
        np.testing.assert_allclose(sorted(moved), want, atol=1e-5, err_msg=f"frame {k}")


def test_an_updater_with_dt_is_manims_per_frame_python() -> None:
    with pytest.raises(IdiomError, match="add_updater"):
        TL.Scene().camera.frame.add_updater(lambda m, dt: m.shift(dt * C.RIGHT))


def _followed_to_the_end(s, x):
    """ap1-u6c01 S07_NoLoss's ending: the frame follows `x`, then Manim's `clear_updaters`
    (refused); `x` keeps moving after it."""
    s.camera.frame.add_updater(lambda m: m.move_to([x.value, 0, 0]))
    with pytest.raises(NotImplementedError, match=r"Drop the call, and the camera follows its value to the scene's "
                                                  r"end\.$"):
        s.camera.frame.clear_updaters()
    s.add(square())  # the remedy: the call dropped
    s.timeline = TL.Sequential(x.animate(run_time=1, rate_func=R.linear).set_value(1.0),  # before Manim's clear
                               x.animate(run_time=1, rate_func=R.linear).set_value(3.0))  # after it


def test_clear_updaters_is_refused_and_dropping_it_builds() -> None:
    s = TL.Scene(fps=10)
    _followed_to_the_end(s, ValueTracker(0.0))
    s.to_wire()


@pytest.mark.parametrize("before", ["nothing", "an updater to a point", "a following updater, then a point"])
def test_clear_updaters_when_nothing_follows_does_nothing(before, pld_ir_build) -> None:
    """Refused only while an updater's centre follows a value (the test above); otherwise
    there is nothing to stop, and the call returns the frame and the scene builds."""
    s = TL.Scene(fps=10)
    s.add(square())
    frame = s.camera.frame
    x = ValueTracker(0.0)
    if before == "an updater to a point":
        frame.add_updater(lambda m: m.move_to([1.0, 0.5, 0]))
    elif before == "a following updater, then a point":
        frame.add_updater(lambda m: m.move_to([x.value, 0, 0]))
        frame.move_to([1.0, 0.5, 0])  # the stated centre replaces the followed one
    assert frame.clear_updaters() is frame
    assert not V._followed(V.view_group(s))
    s.timeline = TL.Sequential(x.animate(run_time=1).set_value(2.0), TL.Wait(0.1))
    assert pld_ir_build(s).returncode == 0


FOLLOWED_STILL = {
    "shift": lambda f, x: f.shift(C.RIGHT),
    "set_y, the centre followed in x": lambda f, x: f.set_y(1.0),
    "scale about a point": lambda f, x: f.scale(0.5, about_point=(1.0, 1.0, 0.0)),
    "move_to an expression": lambda f, x: f.move_to([x.value * 2, 0, 0]),
}


@pytest.mark.parametrize("edit", list(FOLLOWED_STILL))
def test_a_stated_centre_that_still_follows_keeps_clear_updaters_refused(edit) -> None:
    """After a following updater, a stated centre built from the followed one (or another
    expression) still follows, so `clear_updaters` is still refused."""
    s = TL.Scene(fps=10)
    x = ValueTracker(0.0)
    frame = s.camera.frame
    frame.add_updater(lambda m: m.move_to([x.value, 0, 0]))
    FOLLOWED_STILL[edit](frame, x)
    assert V._followed(V.view_group(s))
    with pytest.raises(NotImplementedError, match=r"Drop the call, and the camera follows its value to the scene's "
                                                  r"end\.$"):
        frame.clear_updaters()


@pytest.mark.parametrize("edit", ["move_to a point", "set_x, the centre followed in x only"])
def test_a_stated_centre_of_numbers_ends_the_following(edit, pld_ir_build) -> None:
    s = TL.Scene(fps=10)
    s.add(square())
    x = ValueTracker(0.0)
    frame = s.camera.frame
    frame.add_updater(lambda m: m.move_to([x.value, 0, 0]))
    if edit == "move_to a point":
        frame.move_to([1.0, 0.5, 0])
    else:
        frame.set_x(2.0)
    assert not V._followed(V.view_group(s))
    assert frame.clear_updaters() is frame
    s.timeline = TL.Sequential(x.animate(run_time=1).set_value(2.0), TL.Wait(0.1))
    assert pld_ir_build(s).returncode == 0


def test_a_centre_stated_as_an_expression_with_no_updater_clears_nothing() -> None:
    """Fix 5's case: no updater, so `clear_updaters` has nothing to stop, though the frame
    follows the value it was given."""
    s = TL.Scene(fps=10)
    x = ValueTracker(0.0)
    frame = s.camera.frame
    frame.move_to([x.value, 0, 0])
    assert V._followed(V.view_group(s))
    assert frame.clear_updaters() is frame


def test_after_the_dropped_clear_the_camera_still_follows(pld_ir_build) -> None:
    """The named difference, as a fact: where Manim's camera stops at x = 1, this one follows
    the value to the scene's end, so the square (at x 0..1) is drawn 3 units left at the end."""
    s = TL.Scene(fps=10)
    _followed_to_the_end(s, ValueTracker(0.0))
    assert pld_ir_build(s).returncode == 0
    last = int(round(2.0 * 10))
    snap = pld_ir_build.snapshot_json(last)
    draws = [d for step in snap["overlay"]["steps"] for d in step["draws"]]
    tx = [struct.unpack(">f", bytes.fromhex(d["transform"]["m"][4].split(":")[1]))[0] for d in draws]
    assert tx and all(abs(x - (-3.0)) < 1e-6 for x in tx), tx


def test_a_size_held_on_screen_through_the_live_width() -> None:
    """calcab-u4c05 S05_LocalLinearity's updater `m.set_stroke(width=base * frame.width /
    config.frame_width)`, written as an expression of the zoom: it builds."""
    s = TL.Scene(fps=10)
    sq = square()
    s.add(sq)
    sq.set_stroke(width=4 * s.camera.frame.live.width / W)
    s.timeline = TL.Sequential(s.camera.frame.animate(run_time=1).set(width=W / 4))
    s.to_wire()


# -- saved state -----------------------------------------------------------------------------
def test_save_state_is_refused_and_its_remedy_builds() -> None:
    s = TL.Scene(fps=10)
    s.add(square())
    frame = s.camera.frame
    with pytest.raises(IdiomError, match=r"frame\.animate\.move_to\(c\)\.set\(height=h\)"):
        frame.save_state()
    c, h = frame.get_center(), frame.height  # the remedy, as worded
    s.timeline = TL.Sequential(frame.animate(run_time=1).set(width=4).move_to((1, 1, 0)),
                               frame.animate(run_time=1).move_to(c).set(height=h))
    s.to_wire()


def test_restore_of_the_frame_is_refused_with_the_frames_text_and_its_remedy_builds() -> None:
    import palladion as P
    from palladion.compat.table import SAVE_STATE_FRAME

    s = TL.Scene(fps=10)
    s.add(square())
    frame = s.camera.frame
    with pytest.raises(DiagnosticError) as e:
        P.Restore(frame)  # Manim's `Restore(self.camera.frame)`
    assert e.value.code == "MANIM_IDIOM" and SAVE_STATE_FRAME in str(e.value)
    c, h = frame.get_center(), frame.height  # the remedy, as worded
    s.timeline = TL.Sequential(frame.animate(run_time=1).set(width=4).move_to((1, 1, 0)),
                               frame.animate(run_time=1).move_to(c).set(height=h))
    s.to_wire()


# -- scene.add(frame) and scene.remove(frame) ------------------------------------------------
def test_adding_and_removing_the_frame_changes_no_byte(one_site) -> None:
    def build(touch: bool) -> bytes:
        s = TL.Scene(fps=10)
        a = square()
        if touch:
            s.add(s.camera.frame)
        s.add(a, square(0.5, (2.0, 0.0), key="b"))
        if touch:
            s.add(s.camera.frame)
            s.remove(s.camera.frame)
        s.timeline = TL.Sequential(a.animate(run_time=1).shift(C.RIGHT))
        return s.to_wire()

    assert build(True) == build(False)


def test_adding_the_frame_beside_a_replacement_changes_nothing(one_site) -> None:
    def build(touch: bool):
        s = TL.Scene(fps=10)
        a, b = square(key="a"), square(0.5, (2.0, 0.0), key="b")
        g = M.VGroup(a)
        s.add(g)
        if touch:
            s.add(s.camera.frame)
        s.timeline = TL.Sequential(TL.ReplacementTransform(a, b) if hasattr(TL, "ReplacementTransform")
                                   else _replacement(a, b))
        try:
            return s.to_wire()
        except Exception as e:  # noqa: BLE001 -- compared: the same refusal either way
            return type(e), str(e)

    assert build(True) == build(False)


def _replacement(a, b):
    from palladion.animation import ReplacementTransform

    return ReplacementTransform(a, b)


def test_frame_animation_is_an_animation() -> None:
    assert issubclass(FrameAnimation, Animation)
