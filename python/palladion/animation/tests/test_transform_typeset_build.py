"""A change of shape between typeset subjects built the way a script runs (`palladion.run(scene)` with
`--build`, its measurements from the typesetting library's tool): one export, handed to
the daemon, whose package check a glyph whose outline changes has to pass. The wire-level tests
(`test_transform_typeset`) never reach that check. What is asserted is read off the frames of the
package the run wrote (`test_transform_owned_build._run`). Needs the release build's palladiond and
pld-measure: skips without them, unless PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import os
import shutil
from pathlib import Path

import numpy as np
import pytest

from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait

from . import golden
from .test_transform_typeset import keyed_pairs


@pytest.fixture(scope="module")
def daemon():
    """A runtime directory for this module's own daemon; the tool's path."""
    from palladion.client import Client, default_daemon
    from palladion.tex.structure import typeset_tool

    tool = typeset_tool()
    if tool is None or not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond or pld-measure: build the release preset")
        pytest.skip("no palladiond or pld-measure (build the release preset)")
    rt = Path("/tmp") / f"pldrt-v5-typeset-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    with pytest.MonkeyPatch.context() as mp:
        mp.setenv("PALLADION_RUNTIME_DIR", str(rt))
        try:
            yield tool
        finally:
            Client().stop(wait=10)
            shutil.rmtree(rt, ignore_errors=True)


@pytest.fixture
def release(daemon):
    """The tool's provider, set (the measure slot is emptied for every test)."""
    from palladion.tex.structure import TypesetToolProvider

    with using_measure_provider(TypesetToolProvider(daemon)) as p:
        yield p


def _run(scene, tmp_path, pld_ir):
    from .test_transform_owned_build import _run

    return _run(scene, tmp_path, pld_ir)


def _cell(case: str):
    """What is on screen, the plays, the last of them the change of shape."""
    from palladion import (RED, DecimalNumber, FadeToColor, MathTex, ReplacementTransform, Text,
                           TransformFromCopy)

    if case == "equation into fewer glyphs":
        a = MathTex("a^2", "+", "b^2")
        return a, [ReplacementTransform(a, MathTex("c^2"))]
    if case == "copy of an equation into more glyphs":
        a = MathTex("c^2")
        return a, [TransformFromCopy(a, MathTex("a^2", "+", "b^2"))]
    if case == "text":
        a = Text("Hello")
        return a, [ReplacementTransform(a, Text("World"))]
    if case == "number":
        a = DecimalNumber(3.14)
        return a, [ReplacementTransform(a, DecimalNumber(42.5))]
    a = MathTex("x", "+", "y")  # reddened, then changed
    return a, [FadeToColor(a, RED), ReplacementTransform(a, MathTex("x", "-", "y"))]


def _figure(points: np.ndarray) -> np.ndarray:
    """What a filled outline covers: its area, and its moments about the axes to the second order. The outline is
    known by them however its curves are cut, and with each contour closed or left to the fill to close."""
    curves = points[:, :2].reshape(-1, 4, 2)
    pieces, start = list(curves), 0
    for i, c in enumerate(curves):
        if i + 1 == len(curves) or not np.array_equal(curves[i + 1][0], c[3]):
            a, b = c[3], curves[start][0]
            pieces.append(np.array([a, a + (b - a) / 3, a + 2 * (b - a) / 3, b]))
            start = i + 1
    p = np.array(pieces)
    at, weight = np.polynomial.legendre.leggauss(8)
    t = ((at + 1) / 2)[:, None, None]
    x, y = np.moveaxis((1 - t) ** 3 * p[:, 0] + 3 * (1 - t) ** 2 * t * p[:, 1] + 3 * (1 - t) * t ** 2 * p[:, 2]
                       + t ** 3 * p[:, 3], -1, 0)
    dy = np.moveaxis(3 * ((1 - t) ** 2 * (p[:, 1] - p[:, 0]) + 2 * (1 - t) * t * (p[:, 2] - p[:, 1])
                          + t ** 2 * (p[:, 3] - p[:, 2])), -1, 0)[1]
    each = np.stack([x, x ** 2 / 2, x * y, x ** 3 / 3, x * y ** 2]) * dy
    return np.einsum("i,kij->k", weight / 2, each)


def assert_glyph_into_glyph(ev, play, before: int, after: int) -> None:
    """Every pair of the change `play` is a glyph that becomes a glyph. At the play's first frame, `before` + 1, the
    pair's outline is the one its source glyph drew the frame before, on its own; at `after`, where the play has
    ended, its target glyph draws its own, and the pair's a frame earlier is all but there."""
    def apart(node, k, glyph, own):
        return np.abs(_figure(ev.points(node, k)) - _figure(ev.points(glyph.node, own))).max()

    pairs = golden.pairs(play)
    assert pairs
    for node, (source, _, target, faded) in zip(golden.drawers(play), pairs, strict=True):
        assert source.item is not None and target.item is not None  # each a glyph of its layout
        assert apart(node, before + 1, source, before) < 1e-6, source
        assert apart(node, after - 1, target, after) < 5e-3, target
        assert faded or node is target.node, target  # the target's own glyph is what changes


@pytest.mark.parametrize("case", ["equation into fewer glyphs", "copy of an equation into more glyphs", "text",
                                  "number", "reddened equation"])
def test_a_typeset_morph_builds_through_the_daemon(case, release, pld_ir, tmp_path) -> None:
    """The package the run built changes glyphs into glyphs; a reddened equation's start red and end in the
    target's white."""
    from palladion import RED

    subject, plays = _cell(case)
    scene = Scene(fps=30)
    scene.add(subject)
    scene.timeline = Sequential(Wait(1 / 30), *plays, Wait(1 / 30))
    ev = _run(scene, tmp_path, pld_ir)
    last = len(ev.frames) - 1
    assert_glyph_into_glyph(ev, plays[-1], last - 32, last - 1)
    if case == "reddened equation":
        for node in golden.drawers(plays[-1]):
            assert ev.style(node, last - 31)[:3] == pytest.approx(RED.to_rgb(), abs=1e-6)
            assert ev.style(node, last)[:3] == pytest.approx((1.0, 1.0, 1.0))


@pytest.mark.parametrize("back", [False, True])
def test_a_number_that_follows_a_value_changes_from_and_into_what_it_shows(back, release, pld_ir, tmp_path) -> None:
    """Its slots that show nothing (a sign, digits of larger numbers) come out of points, and go into points."""
    from palladion import DecimalNumber, MathTex, ReplacementTransform, ValueTracker

    v, word = ValueTracker(3.14), MathTex("ab")
    number = DecimalNumber(v.value)
    a, b = (word, number) if back else (number, word)
    scene = Scene(fps=30)
    scene.add(a, v)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b), Wait(2 / 30))
    ev = _run(scene, tmp_path, pld_ir)

    def shown(frame) -> list:
        return sorted(tuple(box[:4]) for box, _ in golden.look(ev, frame) if box[2] - box[0] > .01)

    at, change = (31, 30) if back else (0, 1)
    assert len(shown(at)) == (4 if not back else len(shown(at + 1)))
    for box in shown(change):
        assert min(np.abs(np.subtract(box, x)).max() for x in shown(at)) < .02


def test_a_label_goes_to_where_a_number_that_follows_a_value_will_stand(release, pld_ir, tmp_path) -> None:
    from palladion import DOWN, RIGHT, UP, DecimalNumber, MathTex, ReplacementTransform, Square, ValueTracker

    v, word, label = ValueTracker(3.14), MathTex("ab"), Square(.2, key="label")
    number = DecimalNumber(v.value).move_to((2, 1, 0))
    scene = Scene(fps=30)
    scene.add(word, v, label.shift(2 * DOWN))
    scene.play(ReplacementTransform(word, number), label.animate.next_to(number, RIGHT))
    scene.play(label.animate.shift(UP))
    ev = _run(scene, tmp_path, pld_ir)
    x = ev.prop("label", "translation", 30)[0]
    digits = [box[2] for box, _ in golden.look(ev, 30) if box[2] - box[0] > .01 and box[2] < x - .11]
    assert len(digits) == 4 and x - .1 - max(digits) == pytest.approx(.25, abs=1e-6)


_AFTER_WRITE = golden.load("v5_transform_after_write_typeset")
_COPIES = [c for c in _AFTER_WRITE if c["steps"][-1][2] == "TransformFromCopy"]
_S08 = [c for c in _AFTER_WRITE if c["name"].startswith("S08")]


def _keyed(equation, side: str) -> int:
    """The glyphs of `equation` keyed `<side><index>` in their family's order; how many. An equation declares its
    members when they are read, as the change of shape reads them."""
    def declared(h) -> None:
        for k in h.submobjects:
            declared(k)

    declared(equation)
    glyphs = equation.family_members_with_points()
    for j, g in enumerate(glyphs):
        g.node.key = f"{side}{j}"
    return len(glyphs)


def _copy_after_write(arc: float) -> tuple:
    """The owner's S10 and S13 shape (`v5_transform_after_write_typeset`'s steps): `Write(l1)`,
    then `TransformFromCopy(l1[4], l2[2], path_arc=arc)`, three glyphs into five; the change with its scene."""
    from palladion import DOWN, MathTex, TransformFromCopy, Write

    l1 = MathTex("a", "+", "b", "=", "xyz")
    l2 = MathTex("y", "=", "abcde").shift(2 * DOWN)
    assert (_keyed(l1[4], "s"), _keyed(l2[2], "t")) == (3, 5)
    play = TransformFromCopy(l1[4], l2[2], path_arc=arc)
    scene = Scene(fps=30)
    scene.timeline = Sequential(Write(l1), Wait(1 / 30), play, Wait(1 / 30))
    return scene, play


def _s08() -> tuple:
    """S08's line (`tests/parity/transform/elastic.py:177`, the golden's third case):
    `Write(kform)`, then `ReplacementTransform(kform, karith)` of the whole equation at arc
    0, eight glyphs into seventeen; the change with its scene."""
    from palladion import MathTex, ReplacementTransform, Write

    kform = MathTex(r"K = \tfrac{1}{2} m v^2", color="#6FCF8B", font_size=30).move_to(np.array([0.0, -2.95, 0.0]))
    karith = MathTex(r"\tfrac{1}{2}(2)(3.0)^2 = 9.0\ \text{J}", color="#6FCF8B",
                     font_size=26).move_to(np.array([0.0, -2.95, 0.0]))
    assert (_keyed(kform, "s"), _keyed(karith, "t")) == (8, 17)
    play = ReplacementTransform(kform, karith, run_time=1.6)
    scene = Scene(fps=30)
    scene.timeline = Sequential(Write(kform, run_time=2.0), Wait(1 / 30), play, Wait(1 / 30))
    return scene, play


def _draws_manims_pairs(case, ev, play) -> None:
    """The glyphs changing are Manim's pairs, in its order, and each draws its pair's alpha at every frame. The glyph
    outlines, LaTeX's in Manim, are not compared with Manim's."""
    [written], frames = case["before_frames"], case["frames"]
    start = written + 1  # a frame of the finished equation between the two plays
    assert len(ev.frames) == start + frames + 2
    assert keyed_pairs(play) == case["pairs_at"] and len(golden.drawers(play)) == case["pairs"]
    assert_glyph_into_glyph(ev, play, start - 1, start + frames)
    want = golden.decode(case["style"])  # frames x pairs x 9: fill RGBA, stroke RGBA, width
    for k in range(frames):
        for j, node in enumerate(golden.drawers(play)):
            assert ev.style(node, start + k)[3] == pytest.approx(want[k, j, 3], abs=1e-9), (k, j)


@pytest.mark.parametrize("case", _COPIES, ids=lambda c: c["name"])
def test_a_copy_of_a_written_equations_part_into_more_glyphs_along_an_arc_builds_and_draws_manims_alpha(
        case, release, pld_ir, tmp_path) -> None:
    """Manim repeats two source glyphs as faded copies, which come on with the rate, and the three others hold at 1.
    The paint of each end is what the `Write` before it leaves, its authored value."""
    assert case["before_frames"] == [30] and case["frames"] == 30 and case["rate_func"] == "smooth"
    scene, play = _copy_after_write(case["steps"][-1][-1]["path_arc"])
    _draws_manims_pairs(case, _run(scene, tmp_path, pld_ir), play)


@pytest.mark.parametrize("case", _S08, ids=lambda c: c["name"])
def test_s08s_written_equation_replaced_by_one_of_more_glyphs_draws_manims_pairs_and_alpha(
        case, release, pld_ir, tmp_path) -> None:
    """S08's line: Manim pads the written equation's eight glyphs with nine faded copies
    (the first glyph twice, each other once) to meet the seventeen of the one replacing it. The paint of each end
    is what the `Write` before it leaves, its authored value."""
    assert case["before_frames"] == [60] and case["frames"] == 48 and case["rate_func"] == "smooth"
    assert case["glyphs"] == [8, 17] and [p[1] for p in case["pairs_at"] if p[0] == 0] == [False, True, True]
    scene, play = _s08()
    _draws_manims_pairs(case, _run(scene, tmp_path, pld_ir), play)
