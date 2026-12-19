"""A morph whose source an animation drew or changed before it (`Write`, then
`TransformMatchingShapes` or `ReplacementTransform`: the most common shape of a morph in
the owner's videos). Where a repeated member is Manim's faded copy, the morph's opacity
reads each end's paint; the morph takes it as the timeline holds it when it starts, which
a `Write` leaves at the authored value, so the morph builds and draws Manim's frames of
the source as authored.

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


def _scene(morph_cls, workaround: bool, clock):
    """`Write(a)`, then the morph of `a` into `b`; with `workaround`, the morph of a copy of
    `a` made before the timeline, `a` going on the morph's first frame (the owner's script)."""
    from palladion import FadeOut, Write

    a, b = _families()
    src = a.copy()
    for i, m in enumerate(a):
        m.node.key = f"a{i}"
    for i, m in enumerate(b):
        m.node.key = f"b{i}"
    scene = Scene(fps=30) if clock is None else Scene(fps=30, frame_clock=clock)
    if workaround:
        play = Parallel(morph_cls(src, b, run_time=0.5, key="m"),
                        FadeOut(a, run_time=0.5, rate_func=lambda t: 1.0))
    else:
        play = morph_cls(a, b, run_time=0.5, key="m")
    scene.timeline = Sequential(Write(a, run_time=0.5), play, Wait(1 / 30))
    return scene


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("morph", ["TransformMatchingShapes", "ReplacementTransform"])
def test_write_then_morph_draws_the_frames_of_the_owners_workaround(morph, clock, pld_ir, tmp_path) -> None:
    import numpy as np

    import palladion

    cls = getattr(palladion, morph)
    fix = golden.Evaluated(pld_ir, _scene(cls, False, clock), tmp_path, name="fix")
    work = golden.Evaluated(pld_ir, _scene(cls, True, clock), tmp_path, name="work")
    keys = sorted(k for k in fix.ids if k.startswith("m."))
    assert keys and keys == sorted(k for k in work.ids if k.startswith("m."))
    drew = 0
    for f in range(15, 31):  # the morph, then the target in its place
        for k in keys + ["b0", "b1", "b2"]:
            at = f"{morph}, {k}, frame {f}"
            assert fix.visible(k, f) == work.visible(k, f), at
            if not fix.visible(k, f) or (fix.node(k, f).get("geometry") or {}).get("kind") not in ("Path",
                                                                                                    "PathResource"):
                continue
            drew += 1
            np.testing.assert_allclose(fix.points(k, f), work.points(k, f), rtol=0, atol=golden.TOL, err_msg=at)
            np.testing.assert_allclose(fix.style(k, f), work.style(k, f), rtol=0, atol=golden.TOL, err_msg=at)
        if f < 30:
            assert not fix.visible("a0", f) and not fix.visible("a1", f), f"the written source on screen at {f}"
    assert drew, "nothing of the morph compared"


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


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("kind", ["equation", "label", "text"])
def test_the_owners_write_then_morph_builds(kind, clock) -> None:
    from palladion import Write
    from palladion.mobject import using_measure_provider

    from .signed import signed

    with using_measure_provider(signed()):
        a, morph = _owners(kind)
        scene = Scene(fps=30) if clock is None else Scene(fps=30, frame_clock=clock)
        scene.timeline = Sequential(Write(a), morph)
        assert scene.to_wire()


# -- what the morph reads of the source's paint: every clip on it, an updater's included -----------

def _one_into_two(**circle):
    """A square in a group of one into two circles: Manim's faded copy of the square, so the
    morph's opacity reads each end's paint."""
    from palladion import Circle, Square, VGroup

    s = Square()
    return s, VGroup(s), VGroup(Circle(**circle), Circle(**circle))


def test_a_stroke_width_an_updater_gave_before_the_morph_is_not_taken_as_none() -> None:
    """A square authored with no stroke width, which an updater gives a width of 4 before
    the morph: the morph cannot draw Manim's alpha from the fill alone (the stroke is
    drawn), so it is refused, naming the updater, and its one remedy (the updater added
    after the morph) builds."""
    from palladion import AddUpdater, Circle, RemoveUpdater, ReplacementTransform, Square, VGroup

    def widen(m):
        m.set_stroke(width=4)

    def scene(after: bool):
        s = Square(stroke_width=0)
        targets = [Circle(fill_opacity=1.0, stroke_width=0) for _ in range(2)]
        sc = Scene(fps=30)
        sc.add(s)
        run = [AddUpdater(s, widen), Wait(0.5), RemoveUpdater(s, widen)]
        morph = [s.animate.set_fill(opacity=0.5), ReplacementTransform(VGroup(s), VGroup(*targets))]
        sc.timeline = Sequential(*(morph + run if after else run + morph))
        return sc

    with pytest.raises(NotImplementedError, match=r"the stroke of .* has no width as authored, and an updater gives "
                                                  r"it a width .*: add the updater after the morph$"):
        scene(False).to_wire()
    assert scene(True).to_wire()


def test_an_updater_and_an_animation_that_widen_the_stroke_are_both_named_and_moving_both_draws_as_manim(
        pld_ir, tmp_path) -> None:
    """A square at half fill with no stroke width, widened before the morph by an updater
    (run over a wait, then removed) and by a `.animate` chain: the refusal names both, and
    the edit it words (the chain played after the morph, the updater added after it) builds
    and draws Manim's morph of the stroke of no width into two circles (the square repeated
    as a faded copy): fill alphas (1 - a)·0.5 + a and a, and no stroke."""
    from palladion import AddUpdater, Circle, RemoveUpdater, ReplacementTransform, Square, VGroup
    from palladion.rate import smooth

    def widen(m):
        m.set_stroke(width=4)

    def scene(after: bool):
        s = Square(stroke_width=0, fill_opacity=0.5)
        targets = [Circle(fill_opacity=1.0, stroke_width=0) for _ in range(2)]
        sc = Scene(fps=30)
        sc.add(s)
        updater = [AddUpdater(s, widen), Wait(0.5), RemoveUpdater(s, widen)]
        chain = [s.animate.set_stroke(width=2)]
        morph = [ReplacementTransform(VGroup(s), VGroup(*targets), key="m")]
        # the edit: the chain after the morph (it brings the square back on), the updater after it
        sc.timeline = Sequential(*(morph + chain + updater if after else updater + chain + morph))
        return sc

    with pytest.raises(NotImplementedError, match=r"has no width as authored, and an updater and the `\.animate` "
                                                  r"chain at test_transform_after_write\.py:\d+ give it a width .*: "
                                                  r"play the `\.animate` chain at test_transform_after_write\.py:\d+ "
                                                  r"after the morph, and add the updater after it$"):
        scene(False).to_wire()
    ev = golden.Evaluated(pld_ir, scene(True), tmp_path)
    for k in range(30):
        a = float(smooth(k / 30))
        drawn = [ev.style(f"m.morph.{i}", k) for i in range(2)]
        alphas = sorted(min(max(d[3], 0.0), 1.0) for d in drawn)
        assert np.allclose(alphas, sorted([(1 - a) * 0.5 + a, a]), rtol=0, atol=1e-9), (k, alphas)
        assert all(d[8] == 0.0 for d in drawn), (k, drawn)


def test_widths_given_to_both_ends_before_the_morph_are_all_named_and_moving_them_draws_as_manim(
        pld_ir, tmp_path) -> None:
    """A square at half fill with no stroke width into two circles with none (the square
    repeated as a faded copy), the square given a width of 2 and the circles one of 4 by
    `.animate` chains before the morph: the refusal names both ends and both chains, and
    the edit it words (both chains after the morph) builds and draws Manim's morph of the
    strokes of no width: fill alphas (1 - a)·0.5 + a and a, and no stroke."""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.rate import smooth

    def scene(after: bool):
        s = Square(stroke_width=0, fill_opacity=0.5)
        t = VGroup(*[Circle(fill_opacity=1.0, stroke_width=0) for _ in range(2)])
        sc = Scene(fps=30)
        sc.add(s)
        widen = [s.animate.set_stroke(width=2),
                 t.animate.set_stroke(width=4)]
        morph = [ReplacementTransform(VGroup(s), t, key="m")]
        sc.timeline = Sequential(*(morph + widen if after else widen + morph))
        return sc

    chains = (r"the `\.animate` chain at test_transform_after_write\.py:\d+ and the `\.animate` chain at "
              r"test_transform_after_write\.py:\d+")
    with pytest.raises(NotImplementedError, match=r"the strokes of <Square> and <Circle> have no width as authored, "
                                                  rf"and {chains} give them a width .*: play {chains} after the morph$"):
        scene(False).to_wire()
    ev = golden.Evaluated(pld_ir, scene(True), tmp_path)
    for k in range(30):
        a = float(smooth(k / 30))
        drawn = [ev.style(f"m.morph.{i}", k) for i in range(2)]
        alphas = sorted(min(max(d[3], 0.0), 1.0) for d in drawn)
        assert np.allclose(alphas, sorted([(1 - a) * 0.5 + a, a]), rtol=0, atol=1e-9), (k, alphas)
        assert all(d[8] == 0.0 for d in drawn), (k, drawn)


@pytest.mark.parametrize("solve", ["early", "lazy"])
def test_an_updater_after_the_morph_does_not_unsettle_the_paint_it_read(solve, pld_ir) -> None:
    """An updater of the target's stroke opacity that starts after the morph: its steps start
    after the morph samples the target, so the morph builds, whether the compile read its
    solve before the updaters were written (a `Parallel` of two plays of different lengths
    asks it there) or reads it when the morph is checked."""
    from palladion import AddUpdater, Dot, FadeIn, ReplacementTransform
    from palladion.timeline.compile import _needs_solve

    s, a, b = _one_into_two()
    sc = Scene(fps=30)
    sc.add(a)
    first = [Parallel(FadeIn(Dot(), run_time=0.2), FadeIn(Dot(), run_time=0.3))] if solve == "early" else []
    sc.timeline = Sequential(*first, ReplacementTransform(a, b),
                             AddUpdater(b[1], lambda x: x.set_stroke(opacity=0.5)), Wait(1))
    assert _needs_solve(sc.timeline) == (solve == "early")
    assert sc.to_wire()


def test_an_updater_and_an_animation_of_one_paint_before_the_morph_name_the_updater() -> None:
    """An updater of the square's stroke opacity run over a wait, then removed, and a
    `.animate` chain setting it to 0.8, both before the morph: the chain's value is known
    and the updater's steps are what the morph cannot read, so the refusal names the
    updater, and its remedy (the updater after the morph, the chain kept before it) builds."""
    from palladion import AddUpdater, RemoveUpdater, ReplacementTransform

    def fade(m):
        m.set_stroke(opacity=0.3)

    def scene(after: bool):
        s, a, b = _one_into_two()
        run = [AddUpdater(s, fade), Wait(0.5), RemoveUpdater(s, fade)]
        morph = [s.animate.set_stroke(opacity=0.8), ReplacementTransform(a, b)]
        sc = Scene(fps=30)
        sc.add(a)
        sc.timeline = Sequential(*(morph + run if after else run + morph))
        return sc

    with pytest.raises(NotImplementedError) as refused:
        scene(False).to_wire()
    text = str(refused.value)
    assert "an updater changes the stroke opacity of" in text and "`.animate`" not in text, text
    assert text.endswith("add the updater after the morph"), text
    assert scene(True).to_wire()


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
    stroke is 0.5: the morph admits it (one ratio of fill and stroke, and no stroke width,
    each to within `DRAWABLE_BOUND`), and its first frame holds the release's paint bit for bit."""
    import numpy as np

    by_name = {c["name"]: c for c in AFTER_CASES}
    if name not in by_name:
        pytest.skip("the golden v5_transform_after_write.json has no such case yet: run its generator")
    case = by_name[name]
    ev, objs = morph_golden.compare(case, pld_ir, tmp_path, first=sum(case["before_frames"]), gone=["a"],
                                    timeline=lambda objs, anim: Sequential(objs["w"], anim, Wait(1 / 30)))
    want = golden.decode(case["style"])[0]  # the release's paint of each pair at the morph's first frame
    square = next(i for i in range(case["pairs"]) if want[i][3] not in (0.0, 1.0))
    assert want[square][3] == 0.4999999999999999, want[square]
    got = ev.node(f"play.morph.{square}", sum(case["before_frames"]))["properties"]["fill_opacity"]
    assert float.fromhex(got[0]) == want[square][3]
    assert np.isfinite(want).all()


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("paint", ["half fill and stroke", "half fill, no stroke width"])
def test_write_then_a_repeated_last_member_builds(paint, clock) -> None:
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
    sc = Scene(fps=30) if clock is None else Scene(fps=30, frame_clock=clock)
    sc.timeline = Sequential(Write(a), TransformMatchingShapes(a, b))
    assert sc.to_wire()


def test_an_unknown_stroke_opacity_set_beside_a_known_fill_is_named() -> None:
    """`.animate.set_fill(opacity=.5).set_stroke(opacity=<a live value>)` before the morph:
    the fill is known (0.5) and the stroke is not; the refusal names the stroke, and its
    remedy (the chain after the morph, on the same subject) builds."""
    from palladion import ReplacementTransform, ValueTracker

    def scene(after: bool):
        s, a, b = _one_into_two()
        edit = s.animate.set_fill(opacity=0.5).set_stroke(opacity=ValueTracker(0.8).live.get_value())
        morph = ReplacementTransform(a, b)
        sc = Scene(fps=30)
        sc.add(a)
        sc.timeline = Sequential(*((morph, edit) if after else (edit, morph)))
        return sc

    with pytest.raises(NotImplementedError) as refused:
        scene(False).to_wire()
    text = str(refused.value)
    assert "changes the stroke opacity of" in text and "changes the fill opacity" not in text, text
    assert text.endswith("play the `.animate` chain after the morph"), text
    assert scene(True).to_wire()
