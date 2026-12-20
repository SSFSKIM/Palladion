"""The reveals of typeset subjects (C3 V5, task 14): `Create`, `Uncreate`, `Write`,
`Unwrite` and `DrawBorderThenFill` of an equation, a part, a group of parts, a text and a
letter walk the glyphs (`reveal.declared`), as Manim's walk its glyph paths.

A glyph's own reveal is V6's (`TypesetGlyph._reveal`) and its trim properties V1's; the
frames are compared as compiled wire values (`wiremodel`), not rendered pixels: with a
stand-in reveal of the VMobject form, and with V6's own, each glyph's trim and paint at
every frame against Manim's (`v5_typeset_reveals`). Presence is compared for every glyph of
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
from palladion.mobject.style import STROKE_WIDTH_UNIT, _color
from palladion.theme.colors import RED, WHITE
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.animation import Change
from palladion.timeline.tests.wiremodel import Model
from palladion.core.timing import FLICKS_PER_SECOND as FLICKS

from . import golden
from ..reveal import drawn_members

P = fb.PropertyId
CASES = golden.load("v5_typeset_reveals")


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
    # every other interval (a presence step the model's arm pins to a member's interval, C3 AD17
    # stage C) where the timing table lays it out, in whole frames
    from palladion.timeline.tests import listdiff as LD

    for i, span in LD.solve(model, fps).items():
        spans.setdefault(i, span)
    return spans


def _in_succession(model, fps: int, labels) -> dict:
    """The spans, in frames, of the timeline's intervals `labels`, played one after another
    from the scene's start: each one's length as the wire fixes it (`Preferred`, with
    `Min` and `Max` equal to it)."""
    t, at, out = model.comp.Timing(), 0.0, {}
    for label in labels:
        iv = t.Intervals(model.labels.index(label))
        assert iv.Min() == iv.Preferred() == iv.Max(), f"{label}: a fixed length"
        length = iv.Preferred() * fps / FLICKS
        out[label] = (at, at + length)
        at += length
    return out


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
        laid = _in_succession(model, fps, ("before", "w", "after"))
        assert [b - a for a, b in laid.values()] == [1, frames, 1], f"frames on the wire {laid}, Manim's {frames}"
        spans = _spans(model, fps, laid)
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


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyphs_trim_and_paint_equal_manims(case) -> None:
    _compare(case)


# -- the walk ---------------------------------------------------------------------------------
def test_the_hand_over_declares_what_a_reveal_names_and_the_walk_declares_nothing(fake, monkeypatch) -> None:
    """Fresh, an equation is one member with points (its ink box), and the walk leaves it
    so: a reveal names its subject (`_members_needed`) and the hand-over declares it
    before any item prepares. Declared, its glyphs are the members, in the family's
    order, and inverted as Manim's `invert(recursive=True)` leaves the family: the parts
    reversed, each part's glyphs reversed. A part, and a group of parts of a fresh
    equation, declare it too."""
    from palladion import MathTex, VGroup
    from palladion.animation import Create, Write

    from ..reveal import declared

    eq = MathTex("xy", "+", "z")
    assert eq.family_members_with_points() == [eq] and drawn_members(eq) == [eq]
    _stand_in(monkeypatch)
    play = Create(eq)
    assert play._members_needed() == [eq]
    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(play)
    s.to_wire()
    names = [g.item.source for g in drawn_members(eq)]
    assert eq not in drawn_members(eq) and len(names) == 4
    assert [g.item.source for g in drawn_members(eq, inverted=True)] == names[::-1]
    other = MathTex("xy", "+", "z")
    group = VGroup(other[0], other[2])
    assert Write(group)._members_needed() == [group]
    declared(group)
    walked = drawn_members(group, inverted=True)
    assert [g.index for g in walked] == [3, 1, 0]  # z, then y, x: the group's members reversed, each reversed
    part = MathTex("xy", "+", "z")[0]
    declared(part)
    assert [g.index for g in drawn_members(part)] == [0, 1]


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
    the last glyph's progress at the end is Manim's, a roundoff short of 1, which covers
    the path (`_check_whole`), so the reveal after it builds, as a plain path's does."""
    from palladion.animation import Create, Uncreate
    from palladion.rate import linear
    from palladion.tex import MathTex

    _stand_in(monkeypatch)
    eq = MathTex("x+y")
    s = Scene(fps=30)
    s.timeline = Sequential(Create(eq, lag_ratio=0.2, rate_func=linear), Uncreate(eq))
    s.to_wire()


# -- when the glyphs are declared ------------------------------------------------------------
# An equation's glyphs are declared at the hand-over, before any item prepares, for every
# item that names it (`_members_needed`: the reveals and the morphs), so every item of the
# first export sees the equation as the second does; a count of drawn members declares
# nothing (`_drawn_count`, V6), so reading a `Write`'s timing early changes nothing.


def _exported_twice(build, *, fps: int = 10):
    """The equation `x + y` on screen, then `build(eq)`'s two animations (each 0.5 s,
    keys "a" and "b"): both wires (the same scene written twice), the model of the first,
    its frame spans and the wire index of each glyph node, in the equation's order."""
    from palladion.tex import MathTex

    eq = MathTex("x", "+", "y")
    eq.node.key = "eq"
    s = Scene(fps=fps)
    s.add(eq)
    first, second = build(eq)
    first.key, second.key = "a", "b"
    s.timeline = Sequential(first, second)
    wires = s.to_wire(), s.to_wire()
    model = Model(wires[0])
    half = fps // 2
    spans = _spans(model, fps, {"a": (0, half), "b": (half, 2 * half)})
    at = model.node("eq")
    wired = [i for i, parent in enumerate(model.parents) if parent == at]
    glyphs = [wired[eq.node.children.index(g.node)] for g in eq.family_members_with_points()]
    assert len(glyphs) == 3 and all(isinstance(g, TypesetGlyph) for g in eq.family_members_with_points())
    return wires, model, spans, at, glyphs


def _value(model, spans, node, pid, frame) -> tuple:
    return model.value(node, pid, frame, spans, unset=UNSET[pid])


@pytest.mark.parametrize("second", ["Unwrite", "Uncreate", "DrawBorderThenFill"])
def test_a_colour_faded_onto_an_equation_before_a_reveal_reaches_its_glyphs(second, fake, monkeypatch) -> None:
    """`FadeToColor(eq, RED)`, then a reveal that declares the glyphs: the fade is written
    on the glyph nodes in the first export too, and both exports are the same."""
    import palladion

    _stand_in(monkeypatch)
    wires, model, spans, _, glyphs = _exported_twice(
        lambda eq: (palladion.FadeToColor(eq, RED, run_time=0.5), getattr(palladion, second)(eq, run_time=0.5)))
    assert wires[0] == wires[1]
    red = tuple(_color(RED))
    for g in glyphs:
        for frame in (5, 7):
            np.testing.assert_allclose(_value(model, spans, g, P.FillColor, frame), red, atol=1e-6)
        if second == "Uncreate":
            continue  # no outline
        # The outline is drawn in the glyph's stroke colour, which the fade made red.
        outlined = [k for k in range(5, 11) if _value(model, spans, g, P.StrokeWidth, k)[0] > 0
                    and _value(model, spans, g, P.StrokeOpacity, k)[0] > 0]
        assert outlined, "the outline shows on some frame of the reveal"
        for k in outlined:
            np.testing.assert_allclose(_value(model, spans, g, P.StrokeColor, k), red, atol=1e-6)


@pytest.mark.parametrize("second", ["Write", "Create"])
def test_a_fade_in_before_a_reveal_is_inherited_by_the_glyphs(second, fake, monkeypatch) -> None:
    """`FadeIn(eq)`, then a reveal that declares the glyphs: the fade is on the
    equation's node, which the glyph nodes hang under, so they inherit it; both exports
    are the same."""
    import palladion

    _stand_in(monkeypatch)
    wires, model, spans, at, glyphs = _exported_twice(
        lambda eq: (palladion.FadeIn(eq, run_time=0.5), getattr(palladion, second)(eq, run_time=0.5)))
    assert wires[0] == wires[1]
    faded = [_value(model, spans, at, P.Opacity, k)[0] for k in (0, 2, 5)]
    assert faded[0] == 0.0 and 0.0 < faded[1] < 1.0 and faded[2] == 1.0
    for g in glyphs:
        assert all(_value(model, spans, g, P.Opacity, k) == (1.0,) for k in range(11))


def test_a_shift_before_write_is_inherited_by_the_glyphs(fake, monkeypatch) -> None:
    """`eq.animate.shift(UP)`, then `Write(eq)`: the shift is the equation's node's, and
    the glyph nodes under it keep their own place; both exports are the same."""
    from palladion import UP, Write

    _stand_in(monkeypatch)
    wires, model, spans, at, glyphs = _exported_twice(
        lambda eq: (eq.animate(run_time=0.5).shift(UP), Write(eq, run_time=0.5)))
    assert wires[0] == wires[1]
    lift = _value(model, spans, at, P.Translation, 5)[1] - _value(model, spans, at, P.Translation, 0)[1]
    assert lift == pytest.approx(1.0)
    for g in glyphs:
        assert len({_value(model, spans, g, P.Translation, k) for k in range(11)}) == 1


def test_a_lagged_fade_in_before_write_is_the_same_in_both_exports(fake, monkeypatch) -> None:
    """Finding (a): `FadeIn(eq, lag_ratio=0.5)`, then `Write(eq)`. In the first export the
    fade staggers the lazy equation as one member, in the second each glyph."""
    from palladion import FadeIn, Write

    _stand_in(monkeypatch)
    wires, *_ = _exported_twice(lambda eq: (FadeIn(eq, lag_ratio=0.5, run_time=0.5), Write(eq, run_time=0.5)))
    assert wires[0] == wires[1]


def test_writes_timing_read_before_a_parent_only_paint_changes_nothing(fake, monkeypatch) -> None:
    """Finding (b): reading `Write(eq).run_time` counts the glyphs, which declares them
    today, before `eq.set_fill(RED, family=False)`. Manim's parent-only paint leaves the
    glyphs white whether or not the time was read; here an undeclared equation's glyphs
    start from its own paint, so they are red when the read did not come first."""
    from palladion import Write
    from palladion.tex import MathTex

    _stand_in(monkeypatch)
    white = tuple(_color(WHITE))
    for read in (True, False):
        eq = MathTex("x", "+", "y")
        eq.node.key = "eq"
        w = Write(eq)
        if read:
            assert w.run_time == 1
        eq.set_fill(RED, family=False)
        s = Scene(fps=10)
        s.add(eq)
        s.timeline = Sequential(w)
        model = Model(s.to_wire())
        at = model.node("eq")
        drawn = [i for i, parent in enumerate(model.parents) if parent == at]
        assert len(drawn) == 3
        for g in drawn:
            assert model.base.get((g, P.FillColor)) == white, f"read first: {read}"


def test_an_unscheduled_writes_timing_read_changes_nothing_drawn(fake) -> None:
    """Finding (c): `Write(eq).run_time` read and never played declares the glyphs of
    `MathTex(r"\\not=", fill_opacity=0.5)` today, and its overlapping glyphs are then
    drawn one by one at half opacity (AD10) where the lazy equation draws as one."""
    from palladion import Write
    from palladion.tex import MathTex

    wires = []
    for read in (False, True):
        eq = MathTex(r"\not=", fill_opacity=0.5)
        eq.node.key = "eq"
        if read:
            Write(eq).run_time
        s = Scene(fps=10)
        s.add(eq)
        wires.append(s.to_wire())
    assert wires[0] == wires[1]


@pytest.mark.parametrize("cls", ["ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"])
def test_a_count_reveal_hides_the_glyphs_a_later_item_declares_in_both_exports(cls, fake, monkeypatch) -> None:
    """`VGroup(Square(), eq)` revealed by count, then `FadeToColor(eq, RED, lag_ratio=.2)`,
    which declares the glyphs at its own `_prepare`, after the reveal's. The reveal
    counts the group's members (the square and the equation) at its set-up, and asks
    the nodes that draw each member's paint when its clips are written, so the glyph
    nodes are the ones hidden at the start in the first export too, as Manim hides the
    glyphs of the equation it sets the opacity of."""
    import palladion
    from palladion.geometry import Square
    from palladion.mobject import VGroup
    from palladion.tex import MathTex

    eq = MathTex("x", "+", "y")
    eq.node.key = "eq"
    g = VGroup(Square(), eq)
    s = Scene(fps=10)
    s.add(g)
    s.timeline = Sequential(getattr(palladion, cls)(g, key="a"), palladion.FadeToColor(eq, RED, lag_ratio=0.2, key="b"))
    wires = s.to_wire(), s.to_wire()
    for wire in wires:
        model = Model(wire)
        spans = _spans(model, 10, {"a": (0, 10), "b": (10, 20)})
        at = model.node("eq")
        drawn = [i for i, parent in enumerate(model.parents) if parent == at]
        assert len(drawn) == 3
        for n in drawn:
            assert _value(model, spans, n, P.FillOpacity, 0) == (0.0,)
            assert _value(model, spans, n, P.StrokeOpacity, 0) == (0.0,)
    assert wires[0] == wires[1]


@pytest.mark.parametrize("cls", ["ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"])
def test_a_count_reveal_then_a_morph_hides_and_shows_the_glyphs_the_morph_takes(cls, fake) -> None:
    """`VGroup(eq, Square())` revealed by count, then `ReplacementTransform(eq, ...)`,
    which names the equation's glyphs (`_members_needed`). In the one export an author's
    run makes, the reveal hides the glyph nodes at the start (Manim sets the opacity of
    the equation's glyphs) and shows them by its end, and those glyphs are the morph's
    sources; a second export is the same bytes."""
    import palladion
    from palladion import MathTex, ReplacementTransform, Square, VGroup

    eq = MathTex("x", "+", "y")
    eq.node.key = "eq"
    g = VGroup(eq, Square().shift([2.0, 0.0, 0.0]))
    s = Scene(fps=10)
    s.add(g)
    s.timeline = Sequential(getattr(palladion, cls)(g, key="a"),
                            ReplacementTransform(eq, MathTex("x", "-", "y"), key="b"))
    wire = s.to_wire()
    m = Model(wire)
    spans = _spans(m, 10, {"a": (0, 10), "b": (10, 20)})
    at = m.node("eq")
    glyphs = [i for i, parent in enumerate(m.parents) if parent == at]
    assert len(glyphs) == 3
    shown = 9 if cls == "ShowIncreasingSubsets" else 4  # one by one shows the equation in the first half only
    for n in glyphs:
        assert _value(m, spans, n, P.FillOpacity, 0) == (0.0,)
        assert _value(m, spans, n, P.FillOpacity, shown) == (1.0,)
    sources = []
    for i in range(m.comp.NodesLength()):
        node = m.comp.Nodes(i)
        if node.KindType() != fb.NodeKind.Path2D:
            continue
        path = fb.Path2D()
        path.Init(node.Kind().Bytes, node.Kind().Pos)
        if path.SourceType() == fb.PathSource.Morph:
            morph = fb.Morph()
            morph.Init(path.Source().Bytes, path.Source().Pos)
            sources.append(morph.Source())
    assert sorted(sources) == glyphs
    assert s.to_wire() == wire


@pytest.mark.parametrize("kind", ["math", "text"])
def test_glyph_metric_survives_lazy_declaration_and_wire(kind):
    from palladion import MathTex, Text, Write
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.text.tests.conftest import Letters

    cls, provider = (MathTex, FakeStructures()) if kind == "math" else (Text, Letters())
    with using_measure_provider(provider):
        eq = cls("AB", glyph_trim_mode="arc_length")
        assert not eq.glyphs_declared
        scene = Scene(fps=30)
        scene.timeline = Sequential(Write(eq))
        comp = Model(scene.to_wire()).comp
        modes = []
        for i in range(comp.NodesLength()):
            n = comp.Nodes(i)
            if n.KindType() == fb.NodeKind.Glyph:
                obj = n.Kind()
                glyph = fb.Glyph()
                glyph.Init(obj.Bytes, obj.Pos)
                modes.append(glyph.TrimMode())
        assert modes == [fb.TrimMode.ArcLength] * 2
    with pytest.raises(ValueError, match="glyph_trim_mode"):
        cls("AB", glyph_trim_mode="guess")
