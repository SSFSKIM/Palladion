"""A glyph's reveal (C3 V6 on AD8): `Create`, `Write` and their kin of an equation, a
text, a part or selection of either, a glyph or a group of them draw each glyph by the
visible range of its own node (the engine's trim on a Glyph node), under the animation's
lag, in the typeset's glyph order.

The layer: the compiled wire's clips, evaluated per glyph and per frame with
`timeline/tests/wiremodel.py` (the engine's clip rules, modelled), against the pinned
Manim's decisions: V5's golden `v5_typeset_reveals` (its test,
`animation/tests/test_typeset_reveals.py`) and this one, `v6_glyph_reveal`, of the cases
V5's leaves out, compared by V5's comparison: compiled wire values, each glyph's
presence before, during and after the play and its range and paint at every frame.
`test_reveal_built.py` checks one frame's geometry and paint as `pld-ir evaluate` gives
them for a package palladiond builds. Neither compares rendered pixels."""

from __future__ import annotations

from dataclasses import replace

import numpy as np
import pytest

import palladion
from palladion.animation.reveal import drawn_members
from palladion.animation.tests import golden
from palladion.animation.tests import test_typeset_reveals as v5
from palladion.core.properties import UNSET
from palladion.glyphs.structure import Structure
from palladion.ir import schema_fb as fb
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures, fake_structure
from palladion.text.tests.conftest import Letters, letters
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.animation import Change
from palladion.timeline.tests.test_animate import Played
from palladion.timeline.tests.wiremodel import Model

P = fb.PropertyId
ALL = golden.load("v6_glyph_reveal")
CASES = [c for c in ALL if "classes" not in c]  # glyphs only: V5's comparison
MIXED = [c for c in ALL if "classes" in c]  # a number, a table, a brace label: glyphs and paths in one walk
# what the mixed cases must hold: a missing one fails here, never skips
assert sorted((c["steps"][-1][2], c["steps"][next(i for i, st in enumerate(c["steps"]) if st[1] == c["subject"]
                                                  and st[0] == "new" and st[2] != "VGroup")][2]) for c in MIXED) == \
    sorted((a, s) for a in ("Write", "Create") for s in ("DecimalNumber", "Table", "BraceLabel")), MIXED
# Our drawn member's class -> Manim's
MANIM_CLASS = {"TexGlyph": "VMobjectFromSVGPath", "TextGlyph": "VMobjectFromSVGPath", "Line": "Line",
               "Brace": "Brace"}


class InklessSpaces(FakeStructures):
    """The fake equation structures, with a space (`\\ `) set as an item that draws
    nothing (no ink), as a typesetter may give it: a glyph that is no drawn member."""

    def _get(self, request):
        if request.source not in self.structures:
            st, src = fake_structure(request.source), request.source.encode()
            items = tuple(replace(it, ink=None) if src[it.source[0]:it.source[1]] == b"\\ " else it
                          for it in st.items)
            self.structures[request.source] = Structure(items, st.syntax)
        return super()._get(request)


class Composed(InklessSpaces):
    """`InklessSpaces` for an equation, `letters` for a text (a table's entries)."""

    def _get(self, request):
        if request.kind == "text":
            key = ("text", request.source)
            if key not in self.structures:
                self.structures[key] = letters(request.source)
            return self.structures[key]
        return super()._get(request)


def _provider(case):
    return Letters() if case["steps"][0][2] == "Text" else InklessSpaces()


def _glyphs(eq) -> list:
    eq._resolve_for_view()
    return eq.family_members_with_points()


def test_a_glyph_answers_a_reveal_with_its_own_nodes_visible_range() -> None:
    with using_measure_provider(FakeStructures()):
        g = _glyphs(palladion.MathTex("x^2"))[1]
    start, end = (lambda p: 0.25 * p), (lambda p: 0.5 + 0.5 * p)
    changes = g._reveal(start, end)
    assert all(isinstance(c, Change) and c.node is g.node for c in changes)
    assert {c.prop: c.value(0.5, (1.0,)) for c in changes} == {"trim_start": (0.125,), "trim_end": (0.75,)}


def test_an_end_given_as_none_is_never_written() -> None:
    """A forward reveal moves the end only: the start the author set stays where it is."""
    with using_measure_provider(FakeStructures()):
        g = _glyphs(palladion.MathTex("x^2"))[0]
    assert [c.prop for c in g._reveal(None, lambda p: p)] == ["trim_end"]
    assert [c.prop for c in g._reveal(lambda p: p, None)] == ["trim_start"]


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyphs_trim_and_paint_equal_manims(case, monkeypatch) -> None:
    """Per glyph and per frame: the trim range, the stroke and the fill, and Write's run
    time and lag from the count of glyphs with ink, as Manim decides them."""
    monkeypatch.setattr(v5, "_provider", _provider)
    v5._compare(case)


def _order(ours: list, case: dict) -> None:
    """Our walk is Manim's family order: member for member the same class, and of two
    members of one class the same one stands left of (below) the other wherever Manim's
    centres are apart (in y, by a row: glyphs of one line sit as their typesetter places
    them, Manim's decimal point low); a path runs the same way (wider than high, or not)."""
    assert [MANIM_CLASS[type(m).__name__] for m in ours] == case["classes"], [type(m).__name__ for m in ours]
    centres = [m.get_center() for m in ours]
    theirs = list(zip(case["owner_x"], case["centre_y"], strict=True))
    for i in range(len(ours)):
        for j in range(i + 1, len(ours)):
            if case["classes"][i] != case["classes"][j]:
                continue
            for axis, apart in ((0, 0.1), (1, 0.5)):
                d = theirs[j][axis] - theirs[i][axis]
                if abs(d) > apart:
                    assert np.sign(float(centres[j][axis] - centres[i][axis])) == np.sign(d), (i, j, axis)
    for m, (w, h) in zip(ours, case["extent"], strict=True):
        if not hasattr(m, "item"):  # a path
            assert (float(m.width) > float(m.height)) == (w > h), m


def _compare_mixed(case) -> None:
    """V5's comparison (`test_typeset_reveals._compare`: the play between one-frame waits,
    presence and every frame's range and paint), for a subject that is its own owner and
    whose drawn members are glyphs and paths, member for member in the walk's order once
    `_order` holds."""
    with using_measure_provider(Composed()):
        objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
        anim, subject = objs["w"], objs[case["subject"]]
        assert objs[case["steps"][0][1]] is subject and not case["add_owner"]  # its own owner (the generator's)
        anim.key = "w"
        fps, frames = case["fps"], case["frames"]
        scene = Scene(fps=fps)
        # The nodes at the top of the subject's family, keyed as they stand (nothing declared):
        # the members the compile's walk finds are found under them on the wire after it.
        tops = {id(m.node): m.node for m in subject.get_family() if m.node is not None and _top(scene, m.node)}
        for i, node in enumerate(tops.values()):
            node.key = f"top{i}"
        if case["add"]:
            scene.add(subject)
        scene.timeline = Sequential(Wait(1 / fps, key="before"), anim, Wait(1 / fps, key="after"))
        model = Model(scene.to_wire())  # the walk declares what it walks (the BraceLabel's label) here
        laid = v5._in_succession(model, fps, ("before", "w", "after"))
        assert [b - a for a, b in laid.values()] == [1, frames, 1], f"frames on the wire {laid}, Manim's {frames}"
        spans = v5._spans(model, fps, laid)
        assert (anim.run_time, anim.rate_func.__name__) == (case["run_time"], case["rate_func"])
        assert anim.lag_ratio == pytest.approx(case["lag_ratio"], abs=1e-15)
        ours = drawn_members(subject)
        assert len(ours) == len(case["owner_x"]), f"{len(ours)} drawn members, Manim's {len(case['owner_x'])}"
        assert case["units"] == list(range(len(ours)))
        _order(ours, case)
        index = []
        for m in ours:
            top = m.node
            while not _top(scene, top):
                top = top.parent
            index.append(_on_wire(model, model.node(top.key), top, m.node))

        def prop(i, pid, k):
            return model.value(index[i], pid, k, spans, unset=UNSET[pid])

        def shown(i, k) -> bool:
            n, on = index[i], True
            while n >= 0:
                on = on and model.value(n, P.Visible, k, spans, unset=UNSET[P.Visible])[0] > 0
                n = model.parents[n]
            return on

        present = case["present"]
        for i in range(len(ours)):
            assert shown(i, 0) == present["before"][i], f"{case['name']}: member {i} on screen before the play"
            for k in range(frames):
                assert shown(i, 1 + k) == present["during"][k][i], f"{case['name']}: member {i} on screen, frame {k}"
            assert shown(i, 1 + frames) == present["after"][i], f"{case['name']}: member {i} on screen after it"
        bounds, style = golden.decode(case["bounds"]), golden.decode(case["style"])
        for k in range(frames + 1):
            for i in range(len(ours)):
                if k == frames and not present["after"][i]:
                    continue  # taken off: nothing of it is drawn
                m, at = style[k, i], f"{case['name']}: member {i}, frame {k}"
                got = (prop(i, P.TrimStart, 1 + k)[0], prop(i, P.TrimEnd, 1 + k)[0])
                np.testing.assert_allclose(got, bounds[k, i], rtol=0, atol=golden.TOL, err_msg=f"{at}: range")
                np.testing.assert_allclose(prop(i, P.FillOpacity, 1 + k)[0], m[3], rtol=0, atol=golden.TOL,
                                           err_msg=f"{at}: fill opacity")
                np.testing.assert_allclose(prop(i, P.StrokeOpacity, 1 + k)[0], m[7], rtol=0, atol=golden.TOL,
                                           err_msg=f"{at}: stroke opacity")
                if m[7] > 0:
                    np.testing.assert_allclose(prop(i, P.StrokeWidth, 1 + k)[0] / STROKE_WIDTH_UNIT, m[8], rtol=0,
                                               atol=golden.TOL, err_msg=f"{at}: stroke width")
                if m[3] > 0:
                    np.testing.assert_allclose(prop(i, P.FillColor, 1 + k)[:3], m[:3], rtol=0, atol=golden.TOL,
                                               err_msg=f"{at}: fill colour")
                if m[7] > 0 and m[8] > 0:
                    np.testing.assert_allclose(prop(i, P.StrokeColor, 1 + k)[:3], m[4:7], rtol=0, atol=golden.TOL,
                                               err_msg=f"{at}: stroke colour")


def _top(scene, node) -> bool:
    """Whether `node` stands at the top of what a scene draws (no parent, or the root's)."""
    return node.parent is None or node.parent is scene.root


def _on_wire(model, at: int, root, node) -> int:
    """The wire index of `node`, a descendant of `root` (whose wire index is `at`): the
    same path of child positions down the wire's tree, the emitter keeping each node's
    children in order."""
    path, n = [], node
    while n is not root:
        path.append(next(i for i, c in enumerate(n.parent.children) if c is n))
        n = n.parent
    for i in reversed(path):
        at = [k for k, parent in enumerate(model.parents) if parent == at][i]
    assert model.types[at] == node.type_name, (model.types[at], node.type_name)
    return at


@pytest.mark.parametrize("case", MIXED, ids=[c["name"] for c in MIXED])
def test_a_typeset_inside_a_shape_reveals_in_one_walk_with_its_paths(case) -> None:
    """A DecimalNumber, a Table and a BraceLabel build under Write and Create, and every
    drawn member, glyph or path, has Manim's trim range and paint at every frame, under
    the lag, in Manim's family order."""
    _compare_mixed(case)


def _played(subject, anim, provider_glyphs):
    anim.key = "play"
    s = Scene(fps=30)
    s.add(subject)  # on screen, so its glyph nodes are in the scene's tree (as V5's comparison has it)
    s.timeline = Sequential(anim, Wait(1 / 30, key="after"))
    pl = Played(s, "play", "after")
    index = {id(g): next(i for i, n in enumerate(pl.order) if n is g.node) for g in provider_glyphs}

    def prop(g, pid, frame):
        return pl.model.value(index[id(g)], pid, frame, pl.spans, unset=UNSET[pid])

    return pl, prop


@pytest.mark.parametrize("make", ["Write", "Create", "DrawBorderThenFill"])
@pytest.mark.parametrize("typeset", ["MathTex", "Text"])
def test_a_finished_reveal_leaves_every_glyph_whole_and_painted_as_before(make, typeset) -> None:
    """From the play's end on, each glyph's range is exactly [0, 1] (the engine draws it
    from its resource again) and its paint is its own, as Manim's `finish()` leaves it."""
    with using_measure_provider(FakeStructures() if typeset == "MathTex" else Letters()):
        subject = getattr(palladion, typeset)("x+y" if typeset == "MathTex" else "abc", color=palladion.RED)
        glyphs = _glyphs(subject)
        before = {id(g): {pid: g.node.base(name) for pid, name in (
            (P.FillOpacity, "fill_opacity"), (P.StrokeWidth, "stroke_width"), (P.StrokeColor, "stroke_color"))}
            for g in glyphs}
        anim = getattr(palladion, make)(subject)
        pl, prop = _played(subject, anim, glyphs)
        end = pl.spans[pl.model.labels.index("play")][1]
        for g in glyphs:
            for frame in (end, end + 1):
                assert prop(g, P.TrimStart, frame) == (0.0,) and prop(g, P.TrimEnd, frame) == (1.0,), (g, frame)
                for pid, value in before[id(g)].items():
                    want = tuple(float(v) for v in value) if isinstance(value, tuple) else (float(value),)
                    # within rounding: a lagged member's progress at the end is 1 less an ulp
                    # or two (`1.4 - 0.4`), in Manim's arithmetic as in ours
                    assert prop(g, pid, frame) == pytest.approx(want, rel=0, abs=1e-12), (g, pid, frame)


def test_a_glyph_with_no_ink_is_neither_counted_nor_revealed() -> None:
    """Manim's space has no points: Write counts and reveals the glyphs with ink only."""
    with using_measure_provider(InklessSpaces()):
        eq = palladion.MathTex(r"a\ b")
        eq._resolve_for_view()
        every = [g for part in eq for g in part]
        blank = [g for g in every if g.item.ink is None]
        assert len(every) == 3 and len(blank) == 1
        w = palladion.Write(eq)
        assert (w.run_time, w.lag_ratio) == (1, 0.2)
        pl, prop = _played(eq, w, every)
        node = next(i for i, n in enumerate(pl.order) if n is blank[0].node)
        assert not any(pl.model.clips(node, pid) for pid in (P.TrimStart, P.TrimEnd, P.FillOpacity, P.StrokeWidth))


def test_uncreate_after_a_linear_lagged_create_of_an_equation_builds() -> None:
    """A lag of 0.2 over three glyphs leaves the last one's progress a roundoff short of 1
    (`1.4 - 0.4`), as Manim's does; the Uncreate after it reveals each glyph from a range
    that covers it, so it builds, and takes each glyph back to nothing."""
    with using_measure_provider(FakeStructures()):
        eq = palladion.MathTex("x+y")
        glyphs = _glyphs(eq)
        assert len(glyphs) == 3
        create = palladion.Create(eq, lag_ratio=0.2, rate_func=palladion.rate.linear)
        create.key = "create"
        undo = palladion.Uncreate(eq)
        undo.key = "uncreate"
        s = Scene(fps=30)
        s.add(eq)
        s.timeline = Sequential(create, undo)
        pl = Played(s, "create", "uncreate")
        index = {id(g): next(i for i, n in enumerate(pl.order) if n is g.node) for g in glyphs}
        made = pl.spans[pl.model.labels.index("create")][1]
        end = pl.spans[pl.model.labels.index("uncreate")][1]
        for g in glyphs:
            # the left limit at Create's end, which is Uncreate's start: what Create left
            got = pl.model.value(index[id(g)], P.TrimEnd, made, pl.spans, unset=UNSET[P.TrimEnd], left=True)[0]
            assert got == pytest.approx(1.0, abs=1e-12), (g, got)
            assert pl.model.value(index[id(g)], P.TrimEnd, end, pl.spans, unset=UNSET[P.TrimEnd]) == (0.0,), g
