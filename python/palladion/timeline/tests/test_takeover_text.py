"""A text whose fades or reveals overlapped (`timeline.takeover`): what its letters are then, and what may be done with it."""

from __future__ import annotations

import warnings

import pytest

import palladion as P
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.layout import Flex
from palladion.mobject import using_measure_provider


@pytest.fixture
def film(built, tmp_path):  # noqa: F811
    """`film(scene)`: the scene built by the daemon and evaluated at each of its frames."""
    pld_ir, tool = built
    count = iter(range(9))

    def make(s):
        out = tmp_path / f"{next(count)}"
        out.mkdir()
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            return _run(s, out, pld_ir)

    with using_measure_provider(TypesetToolProvider(tool)):
        yield make


def _scene():
    s, t = P.Scene(fps=10), P.Text("hello", key="t")
    for i, letter in enumerate(t):
        letter.node.key = f"t{i}"
    return s, t


@pytest.mark.parametrize("back", ["Write", "DrawBorderThenFill", "FadeIn"])
@pytest.mark.parametrize("before", ["Unwrite", "Write"])
def test_letters_written_again_before_they_are_gone_or_there_end_as_they_were(film, before, back):
    s, t = _scene()
    if before == "Unwrite":
        s.add(t)
    s.play(getattr(P, before)(t, run_time=1), getattr(P, back)(t, run_time=1).delay(.5))
    s.wait(.2)
    s.play(P.Indicate(P.VGroup(t[0]), run_time=.1))  # so that each is drawn by itself in every one
    ev = film(s)
    for i in range(5):
        assert [ev.prop(f"t{i}", p, -1)[0] for p in ("fill_opacity", "trim_start", "trim_end")] == pytest.approx([1., 0., 1.])
        assert ev.prop(f"t{i}", "stroke_opacity", -1)[0] * ev.prop(f"t{i}", "stroke_width", -1)[0] == pytest.approx(0.)


@pytest.mark.parametrize("morph", [
    lambda s, t, u: s.play(P.ReplacementTransform(t, u)), lambda s, t, u: s.play(P.Transform(t, u)),
    lambda s, t, u: s.play(P.TransformMatchingShapes(t, u)), lambda s, t, u: s.play(P.TransformFromCopy(t, u)),
    lambda s, t, u: t.become(u)],
    ids=["ReplacementTransform", "Transform", "TransformMatchingShapes", "TransformFromCopy", "become"])
@pytest.mark.parametrize("held", [False, True], ids=["alone", "in a row"])
def test_a_text_whose_fades_overlapped_is_changed_as_one_whose_fades_did_not(film, morph, held):
    looks = []
    for overlap in (True, False):
        s, t = _scene()
        u = P.Text("dbca", key="u").shift(P.UP)
        x = Flex(t, P.Square(1)) if held else t
        s.add(x)
        if overlap:
            s.play(P.FadeOut(x, run_time=1), P.FadeIn(x, run_time=.6).delay(.5))
        else:
            s.play(P.Sequential(P.FadeOut(x, run_time=.5), P.FadeIn(x, run_time=.6)))
        s.wait(.2)
        morph(s, t, u)
        s.wait(.1)
        ev = film(s)
        looks.append([sorted((n["properties"].get("fill_opacity", [""])[0], n["opacity"], *n["world"])
                             for n in at.values() if n["visible"]) for at in ev.frames[11:]])  # from the end of the fades on
    assert len(looks[0][0]) and looks[0] == looks[1]
