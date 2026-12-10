"""The reveals of typeset subjects (C3 V5, task 14): `Create`, `Uncreate`, `Write`,
`Unwrite` and `DrawBorderThenFill` of an equation, a part, a group of parts, a text and a
letter walk the glyphs (`reveal.declared`), as Manim's walk its glyph paths.

A glyph's own reveal is V6's (`TypesetGlyph._reveal`) and its trim properties V1's (the
Python `Glyph` node has none yet), and pld-ir does not evaluate a glyph-drawn equation
until K9.b. So the frames are checked on the wire (`wiremodel`): with a stand-in reveal
of the VMobject form and the two properties added to `Glyph` for the test, each glyph's
trim and paint at every frame against Manim's (`v5_typeset_reveals`); and with neither,
the same, an expected failure until both land. Presence is not compared: the typeset is
put on screen before the play, so the wire holds its glyph nodes where the scene's tree
does.
"""

from __future__ import annotations

import numpy as np
import pytest

from palladion.core.nodes import Glyph, Prop
from palladion.core.properties import UNSET
from palladion.glyphs.parts import TypesetGlyph
from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.mobject.handle import Mobject
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.timeline import Scene, Sequential
from palladion.timeline.animation import Change
from palladion.timeline.tests.test_animate import Played

from . import golden
from ..reveal import drawn_members

P = fb.PropertyId
CASES = golden.load("v5_typeset_reveals")
WAITS_FOR_V6 = TypesetGlyph._reveal is Mobject._reveal or not hasattr(Glyph, "trim_start")


@pytest.fixture
def fake():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


def _provider(case):
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.text.tests.conftest import Letters

    return Letters() if case["steps"][0][2] == "Text" else FakeStructures()


def _stand_in(monkeypatch) -> None:
    """V6's reveal as the VMobject's (`VMobject._reveal`): the glyph node's trim, and the
    trim properties on `Glyph` (V1's), for this test only."""
    for name, pid in (("trim_start", P.TrimStart), ("trim_end", P.TrimEnd)):
        if not hasattr(Glyph, name):
            prop = Prop(pid, 1)
            prop.__set_name__(Glyph, name)
            monkeypatch.setattr(Glyph, name, prop, raising=False)

    def reveal(self, start, end):
        return [Change(self.node, prop, lambda p, cur, f=f: (f(p),))
                for prop, f in (("trim_start", start), ("trim_end", end)) if f is not None]

    monkeypatch.setattr(TypesetGlyph, "_reveal", reveal)


def _compare(case) -> None:
    with using_measure_provider(_provider(case)):
        objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
        anim, subject = objs["w"], objs[case["subject"]]
        anim.key = "w"
        scene = Scene(fps=case["fps"])
        scene.add(objs[case["steps"][0][1]])  # the typeset on screen, so its glyph nodes stay in the tree

        scene.timeline = Sequential(anim)
        pl = Played(scene, "w")
        assert pl.spans[pl.model.labels.index("w")] == (0, case["frames"])
        assert anim.run_time == case["run_time"], f"run time {anim.run_time}, Manim's {case['run_time']}"
        assert anim.rate_func.__name__ == case["rate_func"]
        assert anim.lag_ratio == pytest.approx(case["lag_ratio"], abs=1e-15)
        ours = subject.family_members_with_points()
        assert all(isinstance(g, TypesetGlyph) for g in ours), ours  # the typeset node draws nothing itself
        assert len(ours) == case["members"], f"{len(ours)} drawn members, Manim's {case['members']}"
        x = [float(g.get_center()[0]) for g in ours]
        # the same glyphs in the same family order: matched by the order of their centres
        assert list(np.argsort(x)) == list(np.argsort(case["centre_x"]))
        pairs = list(zip(np.argsort(x), np.argsort(case["centre_x"]), strict=True))
        index = {id(g): next(i for i, n in enumerate(pl.order) if n is g.node) for g in ours}  # by identity

        def prop(g, pid, k):
            return pl.model.value(index[id(g)], pid, k, pl.spans, unset=UNSET[pid])

        bounds, style = golden.decode(case["bounds"]), golden.decode(case["style"])
        for k in range(case["frames"]):
            for i, j in pairs:
                g, m, at = ours[i], style[k, j], f"{case['name']}: glyph {j}, frame {k}"
                got = (prop(g, P.TrimStart, k)[0], prop(g, P.TrimEnd, k)[0])
                np.testing.assert_allclose(got, bounds[k, j], rtol=0, atol=golden.TOL, err_msg=f"{at}: range")
                np.testing.assert_allclose(prop(g, P.FillOpacity, k)[0], m[3], rtol=0, atol=golden.TOL,
                                           err_msg=f"{at}: fill opacity")
                np.testing.assert_allclose(prop(g, P.StrokeWidth, k)[0] / STROKE_WIDTH_UNIT, m[8], rtol=0,
                                           atol=golden.TOL, err_msg=f"{at}: stroke width")
                np.testing.assert_allclose(prop(g, P.StrokeOpacity, k)[0], m[7], rtol=0, atol=golden.TOL,
                                           err_msg=f"{at}: stroke opacity")
                if m[3] > 0:
                    np.testing.assert_allclose(prop(g, P.FillColor, k)[:3], m[:3], rtol=0, atol=golden.TOL,
                                               err_msg=f"{at}: fill colour")
                if m[7] > 0 and m[8] > 0:
                    np.testing.assert_allclose(prop(g, P.StrokeColor, k)[:3], m[4:7], rtol=0, atol=golden.TOL,
                                               err_msg=f"{at}: stroke colour")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyphs_trim_and_paint_equal_manims_with_a_stand_in_reveal(case, monkeypatch) -> None:
    _stand_in(monkeypatch)
    _compare(case)


@pytest.mark.xfail(WAITS_FOR_V6, strict=True, raises=(NotImplementedError, AttributeError),
                   reason="waits for V6's TypesetGlyph._reveal and V1's trim properties on the Glyph node")
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyphs_trim_and_paint_equal_manims(case) -> None:
    _compare(case)


# -- the walk ---------------------------------------------------------------------------------
def test_the_walk_declares_and_the_typeset_node_is_never_a_member(fake) -> None:
    """Fresh, an equation is one member with points (its ink box); the walk declares it
    first, so its glyphs are the members, in the family's order, and inverted as Manim's
    `invert(recursive=True)` leaves the family: the parts reversed, each part's glyphs
    reversed. A part, and a group of parts of a fresh equation, declare it too."""
    from palladion import MathTex, VGroup

    eq = MathTex("xy", "+", "z")
    assert eq.family_members_with_points() == [eq]
    names = [g.item.source for g in drawn_members(eq)]
    assert [g.item.source for g in drawn_members(eq, inverted=True)] == names[::-1]
    assert eq not in drawn_members(eq)
    other = MathTex("xy", "+", "z")
    group = VGroup(other[0], other[2])
    walked = drawn_members(group, inverted=True)
    assert [g.index for g in walked] == [3, 1, 0]  # z, then y, x: the group's members reversed, each reversed
    assert [g.index for g in drawn_members(MathTex("xy", "+", "z")[0])] == [0, 1]


def test_writes_defaults_count_glyphs_and_letters(fake) -> None:
    from palladion import MathTex, Text
    from palladion.animation import Write
    from palladion.text.tests.conftest import Letters

    w = Write(MathTex("x", "+", "y"))
    assert (w.run_time, w.lag_ratio) == (1, 0.2)
    with using_measure_provider(Letters()):
        w = Write(Text("abcdeghjkmnopqrstuvwx"))
        assert (w.run_time, w.lag_ratio) == (2, 4 / 21)


@pytest.mark.parametrize("cls", ["ShowIncreasingSubsets", "ShowSubmobjectsOneByOne", "SpiralIn"])
def test_the_count_reveals_still_refuse_a_typeset_subject(cls, fake) -> None:
    import palladion
    from palladion import MathTex

    eq = MathTex("x", "+", "y")
    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(getattr(palladion, cls)(eq))
    with pytest.raises(NotImplementedError, match="letters or glyphs"):
        s.to_wire()
