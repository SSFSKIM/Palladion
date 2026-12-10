"""The reveals of typeset subjects (C3 V5, task 14): `Create`, `Uncreate`, `Write`,
`Unwrite` and `DrawBorderThenFill` of an equation, a part, a group of parts, a text and a
letter walk the glyphs (`reveal.declared`), as Manim's walk its glyph paths.

A glyph's own reveal is V6's (`TypesetGlyph._reveal`) and its trim properties V1's (the
Python `Glyph` node has none yet), and pld-ir does not evaluate a glyph-drawn equation
until K9.b. So the frames are checked on the wire (`wiremodel`): with a stand-in reveal
of the VMobject form and the two properties added to `Glyph` for the test, each glyph's
trim and paint at every frame against Manim's (`v5_typeset_reveals`); and with neither,
the same, an expected failure until both land. Presence is compared for every glyph of
the whole equation or text, before, at each frame and after the play's clean-up, as the
wire's visibility steps (each node's and its ancestors') leave it.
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
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.animation import Change
from palladion.timeline.tests.wiremodel import Model
from palladion.core.timing import FLICKS_PER_SECOND as FLICKS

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


def _spans(model, fps: int, laid: dict) -> dict:
    """Each interval's (start, end) in frames: `laid`, label -> span, for the timeline's
    own, and the presence steps the compile pins to them (an interval of no length whose
    start is a fixed offset from an anchor, `Constraint` with lo == hi), followed."""
    t = model.comp.Timing()
    spans = {model.labels.index(k): v for k, v in laid.items()}
    kinds = fb.TimeAnchorKind

    def point(anchor):
        if anchor.Kind() == kinds.SceneStart:
            return 0.0
        span = spans.get(anchor.Index())
        return None if span is None else span[0 if anchor.Kind() == kinds.IntervalStart else 1]

    for _ in range(t.ConstraintsLength() + 1):
        for j in range(t.ConstraintsLength()):
            c = t.Constraints(j)
            a, b = c.A(), c.B()
            at = point(a)
            if at is None or b.Index() in spans or c.Lo() != c.Hi() or t.Intervals(b.Index()).Preferred() != 0:
                continue
            v = at + c.Lo() * fps / FLICKS
            spans[b.Index()] = (v, v)
    return spans


def _compare(case) -> None:
    with using_measure_provider(_provider(case)):
        objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
        anim, subject, owner = objs["w"], objs[case["subject"]], objs[case["steps"][0][1]]
        owner.node.key = "owner"
        anim.key = "w"
        fps, frames = case["fps"], case["frames"]
        scene = Scene(fps=fps)
        if case["add_owner"]:
            scene.add(owner)
        if case["add"]:
            scene.add(subject)
        scene.timeline = Sequential(Wait(1 / fps, key="before"), anim, Wait(1 / fps, key="after"))
        model = Model(scene.to_wire())
        spans = _spans(model, fps, {"before": (0, 1), "w": (1, 1 + frames), "after": (1 + frames, 2 + frames)})
        assert anim.run_time == case["run_time"], f"run time {anim.run_time}, Manim's {case['run_time']}"
        assert anim.rate_func.__name__ == case["rate_func"]
        assert anim.lag_ratio == pytest.approx(case["lag_ratio"], abs=1e-15)
        glyphs = owner.family_members_with_points()  # the whole owner's, declared by the hand-over
        assert all(isinstance(g, TypesetGlyph) for g in glyphs), glyphs  # the typeset node draws nothing itself
        assert len(glyphs) == len(case["owner_x"]), f"{len(glyphs)} glyphs, Manim's {len(case['owner_x'])}"
        # the same glyphs in the same family order (by the order of their centres): glyph i is Manim's i
        x = [float(g.get_center()[0]) for g in glyphs]
        assert list(np.argsort(x)) == list(np.argsort(case["owner_x"]))
        units = subject.family_members_with_points()
        assert [next(i for i, g in enumerate(glyphs) if g is u) for u in units] == case["units"]
        # the glyph nodes on the wire: the owner's node's children there, in its children's order
        at = model.node("owner")
        wired = [i for i, parent in enumerate(model.parents) if parent == at]
        index = {id(g): wired[owner.node.children.index(g.node)] for g in glyphs}

        def prop(g, pid, k):
            return model.value(index[id(g)], pid, k, spans, unset=UNSET[pid])

        def shown(g, k) -> bool:
            n, on = index[id(g)], True
            while n >= 0:
                on = on and model.value(n, P.Visible, k, spans, unset=UNSET[P.Visible])[0] > 0
                n = model.parents[n]
            return on

        present = case["present"]
        for i, g in enumerate(glyphs):
            assert shown(g, 0) == present["before"][i], f"{case['name']}: glyph {i} on screen before the play"
            for k in range(frames):
                assert shown(g, 1 + k) == present["during"][k][i], f"{case['name']}: glyph {i} on screen, frame {k}"
            assert shown(g, 1 + frames) == present["after"][i], f"{case['name']}: glyph {i} on screen after it"
        bounds, style = golden.decode(case["bounds"]), golden.decode(case["style"])
        for k in range(frames + 1):
            for j, i in enumerate(case["units"]):
                g, m, where = glyphs[i], style[k, j], f"{case['name']}: glyph {i}, frame {k}"
                if k == frames and not present["after"][i]:
                    continue  # taken off: nothing of it is drawn
                got = (prop(g, P.TrimStart, 1 + k)[0], prop(g, P.TrimEnd, 1 + k)[0])
                np.testing.assert_allclose(got, bounds[k, j], rtol=0, atol=golden.TOL, err_msg=f"{where}: range")
                np.testing.assert_allclose(prop(g, P.FillOpacity, 1 + k)[0], m[3], rtol=0, atol=golden.TOL,
                                           err_msg=f"{where}: fill opacity")
                np.testing.assert_allclose(prop(g, P.StrokeWidth, 1 + k)[0] / STROKE_WIDTH_UNIT, m[8], rtol=0,
                                           atol=golden.TOL, err_msg=f"{where}: stroke width")
                np.testing.assert_allclose(prop(g, P.StrokeOpacity, 1 + k)[0], m[7], rtol=0, atol=golden.TOL,
                                           err_msg=f"{where}: stroke opacity")
                if m[3] > 0:
                    np.testing.assert_allclose(prop(g, P.FillColor, 1 + k)[:3], m[:3], rtol=0, atol=golden.TOL,
                                               err_msg=f"{where}: fill colour")
                if m[7] > 0 and m[8] > 0:
                    np.testing.assert_allclose(prop(g, P.StrokeColor, 1 + k)[:3], m[4:7], rtol=0, atol=golden.TOL,
                                               err_msg=f"{where}: stroke colour")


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


@pytest.mark.parametrize("cls", ["ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"])
def test_the_count_reveals_of_a_group_of_texts_ask_no_glyph_structure(cls) -> None:
    """They count the group's members and paint each whole: an undeclared text paints on
    its own node, so a provider of ink boxes alone, which has no structure to give, is
    enough, as before the reveals walked glyphs."""
    import palladion
    from palladion import Text, VGroup
    from palladion.mobject.typeset import RecordedBoxes

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.2, 1.0, 0.7))):
        one, two = Text("one"), Text("two")
        s = Scene(fps=30)
        s.add(VGroup(one, two))
        s.timeline = Sequential(getattr(palladion, cls)(VGroup(one, two)))
        s.to_wire()
        assert not getattr(one, "glyphs_declared", False) and one._glyphs is None


def test_a_passing_flash_of_a_fresh_equation_leaves_each_glyph_whole(fake, monkeypatch) -> None:
    """Its clean-up is built from the same declared members as its progress: each glyph
    of an equation never declared before is flashed, and left whole after it."""
    from palladion import MathTex, ShowPassingFlash

    _stand_in(monkeypatch)
    eq = MathTex("x", "+", "y", key="owner")
    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(ShowPassingFlash(eq, key="w"), Wait(1 / 30, key="after"))
    model = Model(s.to_wire())
    spans = _spans(model, 30, {"w": (0, 30), "after": (30, 31)})
    at = model.node("owner")
    wired = [i for i, parent in enumerate(model.parents) if parent == at]
    assert len(wired) == 3 and all(model.types[i] == "Glyph" for i in wired)
    for i in wired:
        assert model.clips(i, P.TrimEnd), "each glyph is flashed"
        assert model.value(i, P.TrimStart, 30, spans, unset=UNSET[P.TrimStart]) == (0.0,)
        assert model.value(i, P.TrimEnd, 30, spans, unset=UNSET[P.TrimEnd]) == (1.0,)


def test_the_inverted_walk_inverts_a_shared_part_once_per_visit(fake) -> None:
    """Manim's recursive `invert` reverses a part held by two groups twice: x, y."""
    from palladion import MathTex, VGroup

    p = MathTex("xy")[0]
    assert [g.index for g in drawn_members(VGroup(VGroup(p), VGroup(p)), inverted=True)] == [0, 1]


def test_a_lagged_create_of_an_equation_ends_each_glyph_whole(fake, monkeypatch) -> None:
    """`Create(MathTex("x+y"), lag_ratio=0.2, rate_func=linear)`, then `Uncreate` of it:
    the last glyph's progress is exactly 1 at the end (`ManimAnimation.alpha`), so its
    range ends whole and the reveal after it builds, as a plain path's does."""
    from palladion.animation import Create, Uncreate
    from palladion.rate import linear
    from palladion.tex import MathTex

    _stand_in(monkeypatch)
    eq = MathTex("x+y")
    s = Scene(fps=30)
    s.timeline = Sequential(Create(eq, lag_ratio=0.2, rate_func=linear), Uncreate(eq))
    s.to_wire()
