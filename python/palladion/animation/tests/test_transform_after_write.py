"""A morph whose source an animation drew or changed before it (`Write`, then
`TransformMatchingShapes` or `ReplacementTransform`: the most common shape of a morph in
the owner's videos). The morph takes each end's paint as the plays and updaters before it
left it, which a `Write` leaves at the authored value, so it draws Manim's frames of the
source as authored.

Manim's side: `v5_transform_family` (the morph of the source as authored) and
`v5_transform_after_write` (the morph after the animation, through the release; skipped
while that golden is not made). The scene the owner's script wrote around the refusal
(the morph of a copy made before the timeline, the written source going on the morph's
first frame) draws the frames the author meant: the fix draws them too."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.timeline import Parallel, Scene, Sequential, Wait

from . import golden, morph_golden
from .test_shape_scripts import apart, drawn

FAMILY = {c["name"]: c for c in golden.load("v5_transform_family")}
AFTER = golden.PARITY / "goldens" / "v5_transform_after_write.json"
AFTER_CASES = golden.load("v5_transform_after_write") if AFTER.is_file() else []


@pytest.mark.parametrize("drawer", ["Write", "DrawBorderThenFill"])
@pytest.mark.parametrize("name", ["two members into three: the first repeated as a faded copy",
                                  "filled members in one proportion, the first repeated"])
def test_a_morph_after_its_source_was_drawn_draws_manims_morph_of_the_source_as_authored(
        name, drawer, pld_ir, tmp_path) -> None:
    """Manim's drawing animations end on the subject as authored (their interpolation at 1
    is the starting copy), so the morph after one draws the family golden's frames from
    the drawing's last frame on."""
    import palladion

    case = dict(FAMILY[name], add=[])  # the drawing brings the source on

    def timeline(objs, anim):
        return Sequential(getattr(palladion, drawer)(objs["a"], run_time=0.5), anim, Wait(1 / 30))

    morph_golden.compare(case, pld_ir, tmp_path, timeline=timeline, first=15, gone=["a"])


@pytest.mark.parametrize("case", AFTER_CASES or [pytest.param(None, marks=pytest.mark.skip(
    reason="goldens/v5_transform_after_write.json is not made yet: run "
           "tests/parity/generators/v5_transform_after_write.py under the pinned release's venv"))],
    ids=lambda c: c["name"] if c else "missing")
def test_the_morph_after_an_animation_of_its_source_equals_manim(case, pld_ir, tmp_path) -> None:
    def timeline(objs, anim):
        return Sequential(*[objs[n] for n in case["before"]], anim, Wait(1 / case["fps"]))

    morph_golden.compare(case, pld_ir, tmp_path, timeline=timeline, first=sum(case["before_frames"]), gone=["a"])


def _families():
    """Two members at half fill and stroke into three at full, the square repeated (a faded
    copy in Manim's alignment, and in `TransformMatchingShapes` the square goes into two)."""
    from palladion import Circle, Square, VGroup

    a = VGroup(Square(side_length=1.0, fill_opacity=0.5).shift((-2.0, 1.0, 0.0)),
               Circle(radius=0.5, fill_opacity=0.5).shift((-2.0, -1.0, 0.0)))
    for m in a:
        m.set_stroke(opacity=0.5)
    b = VGroup(Square(side_length=1.0, fill_opacity=1.0).shift((2.0, 1.5, 0.0)),
               Square(side_length=1.0, fill_opacity=1.0).shift((2.0, 0.0, 0.0)),
               Circle(radius=0.5, fill_opacity=1.0).shift((2.0, -1.5, 0.0)))
    return a, b


def _scene(morph_cls, workaround: bool):
    """`Write(a)`, then the morph of `a` into `b`; with `workaround`, the morph of a copy of
    `a` made before the timeline, `a` going on the morph's first frame (the owner's script)."""
    from palladion import FadeOut, Write

    a, b = _families()
    src = a.copy()
    scene = Scene(fps=30)
    if workaround:
        play = Parallel(morph_cls(src, b, run_time=0.5),
                        FadeOut(a, run_time=0.5, rate_func=lambda t: 1.0))
    else:
        play = morph_cls(a, b, run_time=0.5)
    scene.timeline = Sequential(Write(a, run_time=0.5), play, Wait(1 / 30))
    return scene


@pytest.mark.parametrize("morph", ["TransformMatchingShapes", "ReplacementTransform"])
def test_write_then_morph_draws_the_frames_of_the_owners_workaround(morph, pld_ir, tmp_path) -> None:
    import palladion

    cls = getattr(palladion, morph)
    fix = golden.Evaluated(pld_ir, _scene(cls, False), tmp_path, name="fix")
    work = golden.Evaluated(pld_ir, _scene(cls, True), tmp_path, name="work")
    for f in range(15, 31):  # the morph, then the target in its place
        got, want = drawn(fix, f), drawn(work, f)
        assert got and max(apart(got, want)) <= golden.TOL, f"{morph}, frame {f}"


def _owners(kind: str):
    """The owner's three shapes of a morph after a `Write`, on subjects whose structures are
    recorded (`signed.py`, no daemon): an equation step in which one glyph goes into two
    (the owner's dV = pi r^2 dx into dV = pi [f(x)]^2 dx), one glyph into three (r into
    f(x)), and a text into a shorter one."""
    from palladion import MathTex, ReplacementTransform, Text, TransformMatchingShapes

    if kind == "equation":
        a = MathTex("x^x + a")
        return a, TransformMatchingShapes(a, MathTex("x - x"), run_time=2)
    if kind == "label":
        a = MathTex("x")
        return a, ReplacementTransform(a, MathTex("x - x"), run_time=1.4)
    a = Text("hello")
    return a, TransformMatchingShapes(a, Text("hole"), run_time=1.8)


@pytest.mark.parametrize("kind", ["equation", "label", "text"])
def test_the_owners_write_then_morph_builds(kind) -> None:
    from palladion import Write
    from palladion.mobject import using_measure_provider

    from .signed import signed

    with using_measure_provider(signed()):
        a, morph = _owners(kind)
        scene = Scene(fps=30)
        scene.timeline = Sequential(Write(a), morph)
        assert scene.to_wire()


# -- the paint a morph starts from: what every play and updater before it left ---------------------
def _step(update, m):
    """An updater of `m` for half a second."""
    from palladion import AddUpdater, RemoveUpdater

    return [AddUpdater(m, update), Wait(0.5), RemoveUpdater(m, update)]


def _wide(m):
    m.set_stroke(width=4)


def _faint(m):
    m.set_stroke(opacity=0.3, width=3)


def _live():
    from palladion import ValueTracker

    return ValueTracker(0.8).live.get_value()


BEFORE = {  # what is played on the square and the circles, and the (fill, stroke, width) each has then
    "nothing": (lambda s, t: [Wait(0.1)], (0.5, 1, 0), (1, 1, 0)),
    "an updater": (lambda s, t: _step(_wide, s), (0.5, 1, 4), (1, 1, 0)),
    "an updater, then a play": (lambda s, t: [*_step(_wide, s), s.animate.set_stroke(width=2)], (0.5, 1, 2),
                                (1, 1, 0)),
    "a play of each": (lambda s, t: [s.animate.set_stroke(width=2), t.animate.set_stroke(width=4)], (0.5, 1, 2),
                       (1, 1, 4)),
    "an updater of the opacity, then a play": (
        lambda s, t: [*_step(_faint, s), s.animate.set_stroke(opacity=0.8)], (0.5, 0.8, 3), (1, 1, 0)),
    "an updater of the opacity": (lambda s, t: _step(_faint, s), (0.5, 0.3, 3), (1, 1, 0)),
    "a play to a live value": (
        lambda s, t: [s.animate.set_fill(opacity=0.25).set_stroke(opacity=_live(), width=3)], (0.25, 0.8, 3), (1, 1, 0)),
}


@pytest.mark.parametrize("cls", ["ReplacementTransform", "Transform"])
@pytest.mark.parametrize("before", BEFORE)
def test_a_morph_goes_on_from_the_paint_the_plays_before_it_left(before, cls, pld_ir, tmp_path) -> None:
    """A square into two circles, so it is repeated: Manim's faded copy comes on from opacity 0, at the
    width the square has then. The circles are in sight already, and stay as they are."""
    import palladion
    from palladion import Circle, Square, VGroup
    from palladion.rate import smooth

    plays, start, end = BEFORE[before]
    s = Square(stroke_width=0, fill_opacity=0.5)
    t = VGroup(*(Circle(fill_opacity=1.0, stroke_width=0) for _ in range(2)))
    morph = getattr(palladion, cls)(VGroup(s), t, key="m")
    sc = Scene(fps=30)
    sc.add(s, t)
    sc.timeline = Sequential(*plays(s, t), morph, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, sc, tmp_path)
    first, copy = golden.drawers(morph)
    for k in range(31):
        a, f = float(smooth(k / 30)), ev.spans["m"][0] + k
        want = (1 - a) * np.array(start) + a * np.array(end)
        for m in t:
            np.testing.assert_allclose(ev.style(m.node, f)[[3, 7, 8]], end, rtol=0, atol=golden.TOL, err_msg=str(k))
        if k == 30 and cls == "ReplacementTransform":
            first, copy = (m.node for m in t)  # what drew the change has gone
        np.testing.assert_allclose(ev.style(first, f)[[3, 7, 8]], want, rtol=0, atol=golden.TOL, err_msg=str(k))
        np.testing.assert_allclose(ev.style(copy, f)[[3, 7, 8]], [a, a, want[2]], rtol=0, atol=golden.TOL, err_msg=str(k))


@pytest.mark.parametrize("solve", ["early", "lazy"])
def test_an_updater_after_the_morph_does_not_unsettle_the_paint_it_read(solve, pld_ir) -> None:
    """An updater of the target's stroke opacity that starts after the morph: the morph builds, whether the
    compile read its solve before the updaters were written (a `Parallel` of two plays of different lengths
    asks it there) or reads it later."""
    from palladion import AddUpdater, Circle, Dot, FadeIn, ReplacementTransform, Square, VGroup
    from palladion.timeline.compile import _needs_solve

    a, b = VGroup(Square()), VGroup(Circle(), Circle())
    sc = Scene(fps=30)
    sc.add(a)
    first = [Parallel(FadeIn(Dot(), run_time=0.2), FadeIn(Dot(), run_time=0.3))] if solve == "early" else []
    sc.timeline = Sequential(*first, ReplacementTransform(a, b),
                             AddUpdater(b[1], lambda x: x.set_stroke(opacity=0.5)), Wait(1))
    assert _needs_solve(sc.timeline) == (solve == "early")
    assert sc.to_wire()


def test_compare_paint_takes_a_drawn_stroke_where_the_release_draws_none_for_a_difference() -> None:
    """A stroke of width 4 at alpha 1 where the release's has no width (alpha 1) is drawn
    where Manim draws none: a difference; one of no width on both sides is not compared."""
    import numpy as np

    want = np.array([1, 1, 1, 0.5, 1, 1, 1, 1.0, 0.0])
    with pytest.raises(AssertionError):
        morph_golden.compare_paint(np.array([1, 1, 1, 0.5, 1, 1, 1, 1.0, 4.0]), want, "drawn")
    with pytest.raises(AssertionError):
        morph_golden.compare_paint(np.array([1, 1, 1, 0.5, 1, 1, 1, 1.0, 4.0]), np.r_[want[:7], 0.0, 0.0], "drawn")
    morph_golden.compare_paint(np.array([1, 1, 1, 0.5, 1, 1, 1, 0.3, 0.0]), want, "none")


LAST = ["Write by its default lag over three, then the square written last repeated: half fill and stroke",
        "Write by its default lag over three, then the square written last repeated: no stroke width"]


@pytest.mark.parametrize("name", LAST)
def test_write_by_its_default_lag_leaves_the_releases_paint_and_the_morph_takes_it(name, pld_ir, tmp_path) -> None:
    """Manim 0.20.1's `get_sub_alpha` ends the last of three members at 0.9999999999999999
    (lag 0.2), so its square's half fill is 0.4999999999999999 after the `Write`, where its
    stroke is 0.5: the morph's first frame holds the release's paint bit for bit."""
    by_name = {c["name"]: c for c in AFTER_CASES}
    if name not in by_name:
        pytest.skip("the golden v5_transform_after_write.json has no such case yet: run its generator")
    case = by_name[name]
    ev, objs = morph_golden.compare(case, pld_ir, tmp_path, first=sum(case["before_frames"]), gone=["a"],
                                    timeline=lambda objs, anim: Sequential(objs["w"], anim, Wait(1 / 30)))
    want = golden.decode(case["style"])[0]  # the release's paint of each pair at the morph's first frame
    square = next(i for i in range(case["pairs"]) if want[i][3] not in (0.0, 1.0))
    assert want[square][3] == 0.4999999999999999, want[square]
    got = ev.node(golden.drawers(objs["f"])[square], sum(case["before_frames"]))["properties"]["fill_opacity"]
    assert float.fromhex(got[0]) == want[square][3]
    assert np.isfinite(want).all()


@pytest.mark.parametrize("paint", ["half fill and stroke", "half fill, no stroke width"])
def test_write_then_a_repeated_last_member_builds(paint) -> None:
    """Write (its default lag), then TransformMatchingShapes into the same three shapes and a
    second square: the square, written last, is repeated (Manim's faded copy), and its paint
    at the morph's start is the release's, 1e-16 off the authored value."""
    from palladion import Circle, Square, TransformMatchingShapes, Triangle, VGroup, Write

    half = paint == "half fill and stroke"

    def square(fill: float):
        sq = Square(fill_opacity=fill) if half else Square(fill_opacity=fill, stroke_width=0)
        return sq.set_stroke(opacity=fill) if half else sq

    a = VGroup(Circle(), Triangle(), square(0.5))
    b = VGroup(Circle(), Triangle(), square(1.0), square(1.0))
    sc = Scene(fps=30)
    sc.timeline = Sequential(Write(a), TransformMatchingShapes(a, b))
    assert sc.to_wire()
