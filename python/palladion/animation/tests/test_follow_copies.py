"""A property that follows in Manim's updater form under a play Manim draws from copies
(`follow_copies.py`; C3's form rule): the follow goes on through the play where the copies'
value is the follow's own, and is refused where it is not.

The release's pictures these hold to (Manim CE 0.20.1, 30 fps, Square scenes): under
`x.animate.set_opacity(0)` an updater `m.set_opacity(0.8)` keeps 0.8 on every frame (V10's
case 1); a number whose updater sets its value keeps ticking under its own
`.animate.set_color` (V10's case 5A); `always(sq.next_to, label, RIGHT)` under `Indicate(sq)`
keeps its left edge on the label's side while the copies grow, where this build would hold
the offset of the base shape (0.05 units off at the peak for a 0.5 square). Frames are
evaluated with `pld-ir` (skipped without it); the refusals and what builds need none."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion import (Dot, Indicate, Rectangle, ResumeUpdating, Square, SuspendUpdating, ValueTracker)
from palladion.animation import follow_copies
from palladion.ir.diagnostics import DiagnosticError, registry
from palladion.theme import constants as C
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline.composition import AnimationGroup

from . import golden

CODE = "FOLLOW_ON_COPY_GEOMETRY"
FPS = 30
PLAY = range(3, 3 + FPS)  # the play's frames: after a 0.1 s wait


def keyed(m, key):
    m.node.key = key
    return m


def scene(*handles, middle):
    s = Scene(fps=FPS)
    s.add(*handles)
    s.timeline = Sequential(Wait(0.1), *middle, Wait(0.1))
    return s


def centre(ev, key, k):
    p = ev.points(key, k)
    return (p.min(axis=0) + p.max(axis=0)) / 2


# -- fixed: the follow goes on through the play ------------------------------------------

def test_a_follow_that_sets_the_property_the_play_animates_wins(pld_ir, tmp_path):
    """Case 1 in the updater form: Manim's copies both get 0.8, so the play never fades."""
    t = keyed(ValueTracker(0.8), "t")
    sq = keyed(Square(0.5), "sq")
    sq.always.set_opacity(t.live.get_value())
    ev = golden.Evaluated(pld_ir, scene(sq, t, middle=[sq.animate(run_time=1).set_opacity(0)]), tmp_path)
    for k in PLAY:
        assert ev.style("sq", k)[[3, 7]] == pytest.approx([0.8, 0.8], abs=1e-6), k


def test_a_property_set_to_an_expression_is_the_redraw_form_and_fades(pld_ir, tmp_path):
    """always_redraw's form (a property set to an expression): Manim's copies are untouched, so
    the play draws its own value, which the freeze gives (unchanged)."""
    t = keyed(ValueTracker(0.8), "t")
    sq = keyed(Square(0.5), "sq")
    sq.set_opacity(t.live.get_value())
    ev = golden.Evaluated(pld_ir, scene(sq, t, middle=[sq.animate(run_time=1).set_opacity(0)]), tmp_path)
    assert ev.style("sq", PLAY[-1])[3] < 0.01


@pytest.mark.parametrize("play", [lambda sq: sq.animate(run_time=1).set_color("#FFFF00"),
                                  lambda sq: Indicate(sq, run_time=1)], ids=["animate.set_color", "Indicate"])
def test_a_follow_goes_on_through_its_objects_own_play(pld_ir, tmp_path, play):
    """Case 5A's shape: what the object follows moves while a play of its own runs; Manim's
    copies follow it, so the object does (here it was held where the play began)."""
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.move_to(dot)
    middle = [Parallel(dot.animate(run_time=1).shift(C.RIGHT * 2), play(sq))]
    ev = golden.Evaluated(pld_ir, scene(dot, sq, middle=middle), tmp_path)
    for k in PLAY:
        assert centre(ev, "sq", k)[:2] == pytest.approx(centre(ev, "dot", k)[:2], abs=1e-6), k


def test_a_following_numbers_slots_stay_live_under_its_own_play(monkeypatch):
    """A following number (Manim's `add_updater(set_value)`): its glyph slots' choice and place
    stay live under its own `.animate.set_color`, so its digits tick (V10's case 5A)."""
    from palladion.mobject import using_measure_provider
    from palladion.tex import DecimalNumber
    from palladion.tex.tests.conftest import FakeStructures

    seen = []
    real = follow_copies.plan

    def plan(compiler):
        real(compiler)
        seen.append(set(compiler.__dict__.get("_live", ())))

    monkeypatch.setattr(follow_copies, "plan", plan)
    with using_measure_provider(FakeStructures()):
        t = ValueTracker(20.1)
        d = DecimalNumber(t.live.get_value(), num_decimal_places=1)
        recolour = d.animate(run_time=1).set_color("#FFFF00")
        scene(d, t, middle=[Parallel(t.animate(run_time=1).set_value(20.0), recolour)]).to_wire()
        live = seen[-1]
        for g in d._glyphs:
            assert {(id(g.node), "choice", id(recolour)), (id(g.node), "translation", id(recolour))} <= live


# -- refused: an edge anchor under a play that changes the box ---------------------------

def anchored():
    label = keyed(Rectangle(width=1.2, height=0.5).shift(C.LEFT), "label")
    sq = keyed(Square(0.5), "sq")
    sq.always.next_to(label, C.RIGHT)
    return label, sq


def test_an_edge_anchor_under_a_play_that_resizes_its_object_is_refused():
    label, sq = anchored()
    with pytest.raises(DiagnosticError) as got:
        scene(label, sq, middle=[Indicate(sq, run_time=1)]).to_wire()
    assert got.value.code == CODE
    text = str(got.value)
    assert re.search(
        r"<Square key='sq'> follows through \.always\.next_to\(\.\.\.\) at test_follow_copies\.py:\d+, which places "
        r"it by an edge of its own box, and Indicate at test_follow_copies\.py:\d+ resizes it while it plays\. Manim "
        r"runs the follow on the play's copies of <Square key='sq'>, each placed by its own edge, so <Square "
        r"key='sq'> stays at that edge through the play; this build would keep the offset \.always\.next_to gave "
        r"<Square key='sq'>'s shape before the play, so Square\['sq'\]'s translation would part from Manim's\.",
        text), text
    assert text.endswith(f"Fix: {registry()[CODE].fix}")
    assert "changes what Manim draws" in text


def test_an_edge_anchor_under_a_reveal_is_refused_and_the_remedy_builds():
    """`.always.next_to` under Create (the shape the freeze's tests used to build): refused,
    and the one remedy, applied as worded, builds."""
    from palladion import Create

    label, sq = anchored()
    with pytest.raises(DiagnosticError) as got:
        scene(label, sq, middle=[Create(sq, run_time=1)]).to_wire()
    assert got.value.code == CODE
    text = str(got.value)
    assert re.search(
        r"<Square key='sq'> follows through \.always\.next_to\(\.\.\.\) at test_follow_copies\.py:\d+, which places "
        r"it by an edge of its own box, and Create at test_follow_copies\.py:\d+ reshapes it while it plays\. Manim "
        r"runs the follow on the play's copies of <Square key='sq'>, each placed by its own edge, so <Square "
        r"key='sq'> stays at that edge through the play; this build would keep the offset \.always\.next_to gave "
        r"<Square key='sq'>'s shape before the play, so Square\['sq'\]'s translation would part from Manim's\. "
        r"Fix: Put SuspendUpdating\(obj\) before the play and ResumeUpdating\(obj\) after it\. This changes what "
        r"Manim draws too", text), text
    label, sq = anchored()
    scene(label, sq, middle=[SuspendUpdating(sq), Create(sq, run_time=1), ResumeUpdating(sq)]).to_wire()


def test_the_remedy_as_worded_builds_and_draws_the_play_alone(pld_ir, tmp_path):
    """SuspendUpdating before, ResumeUpdating after: Manim's copies are born suspended and draw
    Indicate alone about the centre (measured equal to the release on every frame)."""
    label, sq = anchored()
    s = scene(label, sq, middle=[SuspendUpdating(sq), Indicate(sq, run_time=1), ResumeUpdating(sq)])
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    c0 = centre(ev, "sq", PLAY[0])
    for k in PLAY:
        assert centre(ev, "sq", k) == pytest.approx(c0, abs=1e-6), k


def test_an_edge_anchor_in_a_group_that_suspends_its_object_first_builds():
    """`AnimationGroup` suspends its group before its members copy it: the copies run nothing."""
    label, sq = anchored()
    scene(label, sq, middle=[AnimationGroup(Indicate(sq, run_time=1))]).to_wire()


@pytest.mark.parametrize("play", [lambda sq: sq.animate(run_time=1).set_color("#FFFF00"),
                                  lambda sq: sq.animate(run_time=1).shift(C.UP)], ids=["set_color", "shift"])
def test_an_edge_anchor_under_a_play_that_keeps_its_box_builds(play):
    label, sq = anchored()
    scene(label, sq, middle=[play(sq)]).to_wire()


def test_a_centre_anchor_under_a_play_that_resizes_its_object_builds():
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.move_to(dot)
    scene(dot, sq, middle=[Indicate(sq, run_time=1)]).to_wire()


def test_a_property_that_follows_in_part_under_a_play_of_the_rest_is_refused():
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.match_x(dot)
    with pytest.raises(DiagnosticError) as got:
        scene(dot, sq, middle=[sq.animate(run_time=1).shift(C.UP)]).to_wire()
    assert got.value.code == CODE
    assert re.search(r"Square\['sq'\]'s translation follows through \.match_x\(\.\.\.\) at test_follow_copies\.py:\d+ "
                     r"in its x only, and <Square key='sq'>\.animate\.shift\(\.\.\.\) at test_follow_copies\.py:\d+ "
                     r"changes its y while it plays\. Manim's copies of <Square key='sq'> keep both, the follow in "
                     r"the one and the play's change in the other; this build would keep one or the other\.",
                     str(got.value)), str(got.value)


def test_no_follow_no_change():
    sq = keyed(Square(0.5), "sq")
    np.testing.assert_equal(len(scene(sq, middle=[Indicate(sq, run_time=1)]).to_wire()) > 0, True)


# -- the mark (`mobject.animate.updater_form`) -----------------------------------------------

def test_the_mark_reads_no_expression_as_a_number(monkeypatch):
    """A base holding expressions inside a tuple or a `Vector` is marked, and compared, by
    identity: no expression is read as a number (a concrete read of live state)."""
    from palladion import Line
    from palladion import expr as X
    from palladion.mobject import animate
    from palladion.mobject.values import Vector

    dot = keyed(Dot(C.LEFT * 2), "dot")
    e = dot.live.get_center()[0]

    def concrete(self, *a):
        raise AssertionError("an expression was read as a number")

    monkeypatch.setattr(X.Expr, "__float__", concrete)
    monkeypatch.setattr(X.Expr, "__bool__", concrete)
    v = Vector([e, 0.0, 0.0])
    assert not animate._same_base((v,), (Vector([e, 0.0, 0.0]),))
    assert animate._same_base((v, 1.0), (v, 1.0))
    sq = keyed(Square(0.5), "sq")
    sq.always.move_to(dot)
    assert "translation" in animate.updater_form(sq.node)
    line = keyed(Line(C.LEFT, C.RIGHT, expression_points=True), "line")  # an expression path (AD6)
    end = dot.live.get_center()
    line.always.put_start_and_end_on(C.LEFT * 3, [end[0], end[1], 0.0])
    assert animate.updater_form(line.node)


def test_a_copy_keeps_the_mark_and_follows_under_its_own_play(pld_ir, tmp_path):
    """Manim's `copy()` carries the updaters, so a copy of an `.always` object follows too:
    here it follows the dot through `Indicate(copy)` while the dot moves (the release's copy's
    centre is the dot's on every play frame, measured)."""
    from palladion.mobject import animate

    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.move_to(dot)
    c = keyed(sq.copy(), "c")
    assert "translation" in animate.updater_form(c.node)
    middle = [Parallel(dot.animate(run_time=1).shift(C.RIGHT * 2), Indicate(c, run_time=1))]
    ev = golden.Evaluated(pld_ir, scene(dot, sq, c, middle=middle), tmp_path)
    for k in PLAY:
        assert centre(ev, "c", k)[:2] == pytest.approx(centre(ev, "dot", k)[:2], abs=1e-6), k
