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
