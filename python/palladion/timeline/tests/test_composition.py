"""Manim's groups beyond the goldens (C3 AD5): two members of a lagged group on one
property, what a member may not be anchored to, paint slots and `.until`, as the wire
says them (`wiremodel.py`; spans from `pld-ir` where the solve decides them)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.animation.tests.golden import Evaluated
from palladion.core import Group as CoreGroup
from palladion.core import Path as CorePath
from palladion.core import Tracker
from palladion.ir import schema_fb as fb
from palladion.rate import linear, smooth
from palladion.theme import constants as C
from palladion.timeline.animation import Animation, Change

from .test_animate import Played
from .wiremodel import Model

P = fb.PropertyId


class Write(Animation):
    """A member that writes `10 · tag + p` to its subjects' opacity (p before its rate function)."""

    def __init__(self, mob, tag: int, prop: str = "opacity", **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.tag, self.prop = tag, prop

    def changes(self):
        return [Change(n, self.prop, lambda p, cur, t=self.tag: (10 * t + p,)) for n in self.subjects()]


def subject(key: str) -> M.Mobject:
    return M.Mobject(CoreGroup(key=key))


def group_values(pld_ir, g, x, frames: int) -> list:
    s = TL.Scene(fps=30)
    s.add(x)
    g.key = "g"
    s.timeline = g
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert ev.spans["g"] == (0, frames)
    return [ev.prop("x", "opacity", k)[0] for k in range(frames + 1)]


@pytest.mark.parametrize("lag", [0, .5, .999999])
def test_a_lagged_groups_later_member_takes_the_property_over_from_where_it_is(pld_ir, lag) -> None:
    """The second goes to 21 from what the first has made of it on its first frame, but for one that starts with the
    first: that has the property all along."""
    x, start = subject("x"), round(30 * lag)
    got = group_values(pld_ir, TL.LaggedStart(Write(x, 1), Write(x, 2), lag_ratio=lag), x, 30 + start)
    assert got[:start] == pytest.approx([10 + k / 30 for k in range(start)])
    assert got[start] == pytest.approx(10 + start / 30 if start else 20.)
    steps = np.diff(got[start:start + 30])
    assert steps == pytest.approx([steps[0]] * 29, abs=2e-3) and got[-1] == pytest.approx(21.)


def test_touching_member_windows_hand_off_on_the_boundary(pld_ir) -> None:
    x = subject("x")
    got = group_values(pld_ir, TL.LaggedStart(Write(x, 1), Write(x, 2), lag_ratio=1), x, 60)
    assert got[29] == pytest.approx(10 + 29 / 30)
    assert got[30] == pytest.approx(20.)
    assert got[60] == pytest.approx(21.)


def test_between_windows_the_value_last_written_holds(pld_ir) -> None:
    x = subject("x")
    got = group_values(pld_ir, TL.LaggedStart(Write(x, 1), Write(x, 2), lag_ratio=1.5), x, 75)
    assert got[30] == pytest.approx(11.0) and got[40] == pytest.approx(11.0)  # A ended, B not begun
    assert got[45] == pytest.approx(20.0) and got[75] == pytest.approx(21.0)


def test_members_on_different_properties_of_one_object_both_apply() -> None:
    x = M.Mobject(CorePath([0, 1, 1, 4], [(0, 0), (1, 0), (1, 1)], key="x"))
    s = TL.Scene(fps=30)
    s.add(x)
    g = TL.AnimationGroup(Write(x, 1), Write(x, 2, prop="fill_opacity"), key="g")
    s.timeline = g
    pl = Played(s, "g")
    assert pl.model.value(pl.index(x), P.Opacity, 30, pl.spans, unset=(1.0,))[0] == pytest.approx(11.0)
    assert pl.model.value(pl.index(x), P.FillOpacity, 30, pl.spans, unset=(1.0,))[0] == pytest.approx(21.0)


def test_a_member_of_a_lagged_group_has_no_start_or_end_to_anchor_to() -> None:
    x, y = subject("x"), subject("y")
    a = Write(x, 1)
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Sequential(TL.LaggedStart(a, Write(x, 2)), Write(y, 3).at(a.end))
    with pytest.raises(ValueError, match="Sequential or Parallel"):
        s.to_wire()
    s.timeline = TL.Sequential(TL.LaggedStart(Write(x, 1).at(1.0), Write(x, 2)))
    with pytest.raises(ValueError, match="anchor the group"):
        s.to_wire()


# -- paint slots (AD5) ------------------------------------------------------------------------
class Morphish(Animation):
    """Stands for a morph: `target` takes `source`'s slot at its end, `source` leaves."""

    def __init__(self, source, target, **kw):
        super().__init__(source, target, **kw)
        self.source, self.target = source, target

    def introduces_at_end(self):
        return [(self.target, self.source)]

    def removes(self):
        return [self.source]


class Show(Animation):
    def introduces(self):
        return list(self.mobjects)


class Hide(Animation):
    def removes(self):
        return list(self.mobjects)


def root_order(s: TL.Scene) -> list:
    model = Model(s.to_wire())
    return [model.keys[i] for i in range(model.comp.NodesLength()) if model.parents[i] == 0]


def test_a_morphs_target_takes_its_sources_slot() -> None:
    a, src, b, tgt = (subject(k) for k in ("a", "src", "b", "tgt"))
    s = TL.Scene(fps=30)
    s.add(a, src, b)
    s.timeline = TL.Sequential(Morphish(src, tgt))
    assert root_order(s) == ["a", "src", "tgt", "b"]


def test_a_morph_listed_before_its_source_takes_its_sources_slot() -> None:
    a, b, c, d = (subject(k) for k in ("a", "b", "c", "d"))
    s = TL.Scene(fps=30)
    s.add(d)
    s.timeline = TL.Parallel(Morphish(a, b).at(3.0), Show(c).at(2.0), Show(a).at(1.0))
    assert root_order(s) == ["d", "a", "b", "c"]


def test_the_scenes_layer_methods_order_the_root_as_manims() -> None:
    a, b, c, d = (subject(k) for k in ("a", "b", "c", "d"))
    s = TL.Scene(fps=30)
    s.add(a, b, c)
    s.bring_to_back(c, b)
    assert root_order(s) == ["c", "b", "a"]
    s.bring_to_front(c)
    assert root_order(s) == ["b", "a", "c"]
    s.add_foreground_mobject(b)
    s.add(d)  # a later add stays under the foreground
    assert root_order(s) == ["a", "c", "d", "b"] and s.foreground_mobjects == [b]
    s.remove_foreground_mobject(b)
    s.add(a)
    assert root_order(s) == ["c", "d", "b", "a"] and s.foreground_mobjects == []


def test_the_layer_methods_reach_into_a_collection_as_manims_restructure() -> None:
    def fresh():
        return [subject(k) for k in ("a", "b", "c", "d")], TL.Scene(fps=30)

    (a, b, c, d), s = fresh()
    s.add(M.Group(a, b, c), d)
    s.bring_to_back(c)  # the group dissolves into its other members, in its place, before c goes first
    assert root_order(s) == ["c", "a", "b", "d"]
    (a, b, c, d), s = fresh()
    s.add(M.Group(a, b, c), d)
    s.bring_to_front(a)
    assert root_order(s) == ["b", "c", "d", "a"]
    (a, b, c, d), s = fresh()
    s.add(a, d)
    s.bring_to_back(M.Group(d, b))  # Manim's remove of the group, by identity, takes nothing off: its
    assert root_order(s) == ["b", "a", "d"]  # list is [G(d, b), a, d], d painted at its last entry (pinned run)


def test_remove_and_clear_take_what_leaves_out_of_the_foreground() -> None:
    a, b, c = (subject(k) for k in ("a", "b", "c"))
    s = TL.Scene(fps=30)
    s.add_foreground_mobjects(a)
    s.remove(a)
    s.add(a, b)
    assert root_order(s) == ["a", "b"] and s.foreground_mobjects == []
    s.add_foreground_mobjects(c)
    s.clear()
    s.add(c, b)
    assert root_order(s) == ["c", "b"] and s.foreground_mobjects == []
    g = M.Group(a, b)
    s.add_foreground_mobjects(g)
    s.remove(a)  # Manim's remove dissolves the foreground list as it does the scene's
    assert s.foreground_mobjects == [b]


def test_a_remove_that_fails_keeps_the_foreground() -> None:
    a, b = (subject(k) for k in ("a", "b"))
    s = TL.Scene(fps=30)
    s.add_foreground_mobjects(a, b)
    before = s.foreground_mobjects

    def boom(*args, **kwargs):
        raise RuntimeError("settle failed")

    s._sync_root = boom
    with pytest.raises(RuntimeError):
        s.remove(a)
    with pytest.raises(RuntimeError):
        s.clear()
    assert s.foreground_mobjects == before


def test_bring_to_back_takes_a_foreground_object_out_of_the_foreground() -> None:
    a, b, c, d = (subject(k) for k in ("a", "b", "c", "d"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.add_foreground_mobjects(b)
    s.add(c)
    assert root_order(s) == ["a", "c", "b"]
    s.bring_to_back(b)  # Manim: removed from both lists, then put first
    assert root_order(s) == ["b", "a", "c"] and s.foreground_mobjects == []
    s.add(d)
    assert root_order(s) == ["b", "a", "c", "d"]


def test_removing_a_member_of_a_foreground_collection_dissolves_it_as_manim() -> None:
    a, b, c, d = (subject(k) for k in ("a", "b", "c", "d"))
    s = TL.Scene(fps=30)
    s.add_foreground_mobjects(M.Group(a, b))
    s.add(c)
    assert root_order(s) == ["c", "a", "b"]
    s.remove_foreground_mobjects(a)
    assert s.foreground_mobjects == [b] and root_order(s) == ["c", "a", "b"]
    s.add(d)  # the foreground (b) goes back on top, out of its collection
    assert root_order(s) == ["c", "a", "d", "b"]


def test_a_foreground_object_stays_above_what_the_timeline_introduces() -> None:
    a, b, c = (subject(k) for k in ("a", "b", "c"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.add_foreground_mobjects(b)
    s.timeline = TL.Sequential(Show(c))
    assert root_order(s) == ["a", "c", "b"]


def test_paint_order_is_the_order_in_which_things_come_on() -> None:
    x, y, z, w = subject("x"), subject("y"), subject("z"), subject("w")
    s = TL.Scene(fps=30)
    s.add(x, y)
    # w comes after z in the tree and before it in time
    s.timeline = TL.Sequential(TL.Parallel(Show(z).at(3.0), Show(w).at(1.0)))
    assert root_order(s) == ["x", "y", "w", "z"]


# -- paint order on re-placement (AD5): z_index first, then the tree order of each node's
# latest placement --------------------------------------------------------------------------
class BringToBack(Animation):
    """A placement at the bottom, as Manim's `Scene.bring_to_back` (V5 names the item)."""

    def __init__(self, *mobjects, **kw):
        super().__init__(*mobjects, run_time=0, **kw)

    def places(self):
        return [(m, "back") for m in self.mobjects]


class BringToFront(Animation):
    """A placement at the top, as Manim's `Scene.bring_to_front`."""

    def __init__(self, *mobjects, **kw):
        super().__init__(*mobjects, run_time=0, **kw)

    def places(self):
        return [(m, "front") for m in self.mobjects]


class CleanUp(Animation):
    """A clean-up's `scene.add` of a target on screen at its end (Manim's FadeTransform
    re-adds the target, which puts it on top), or a placement at the bottom there."""

    def __init__(self, target, how, **kw):
        super().__init__(target, run_time=1, **kw)
        self.how = how

    def places_at_end(self):
        return [(self.mobjects[0], self.how)]


@pytest.mark.parametrize("how", ["front", "back"])
def test_a_clean_up_places_a_node_on_screen_again_at_its_end(how) -> None:
    from palladion.geometry import Square

    a, b = Square(side_length=2, key="a"), Square(side_length=2, key="b").shift([0.5, 0.5, 0])
    s = TL.Scene(fps=30)
    s.add(a, b)  # b, added after a and over it, paints above it
    target, other = (a, b) if how == "front" else (b, a)
    s.timeline = TL.Sequential(TL.Wait(1, key="w"), CleanUp(target, how, key="c"), TL.Wait(1, key="w2"))
    model = Model(s.to_wire())
    (t0, ts), (o0, os_) = z_writes(model, target.key), z_writes(model, other.key)
    assert os_ == [] and len(ts) == 1  # one step, the target's
    assert (t0 < o0 and ts[0] > o0) if how == "front" else (t0 > o0 and ts[0] < o0)
    (clip,) = model.clips(model.node(target.key), P.PaintRank)  # a step pinned to the clean-up's end edge
    t, K = model.comp.Timing(), fb.TimeAnchorKind
    pins = {(t.Constraints(j).A().Kind(), t.Constraints(j).A().Index())
            for j in range(t.ConstraintsLength())
            if (t.Constraints(j).B().Kind(), t.Constraints(j).B().Index()) == (K.IntervalStart, clip.interval)}
    assert pins == {(K.IntervalEnd, model.labels.index("c"))}


def test_a_groups_clean_up_places_after_every_members_start() -> None:
    # Manim begins every member, then cleans each up: b's introduction at the group's
    # start comes before a's re-add at its end, so a ends above b.
    from palladion.geometry import Square

    a, b = Square(side_length=2, key="a"), Square(side_length=2, key="b").shift([0.5, 0.5, 0])
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(TL.AnimationGroup(CleanUp(a, "front"), Show(b)), TL.Wait(1))
    model = Model(s.to_wire())
    (a0, as_), (b0, bs) = z_writes(model, "a"), z_writes(model, "b")
    assert as_ and as_[-1] > (bs[-1] if bs else b0)


class IntroduceAt(Animation):
    """A clean-up that brings an off-screen target on at its end and places it there."""

    def __init__(self, target, how, **kw):
        super().__init__(target, run_time=1, **kw)
        self.how = how

    def introduces_at_end(self):
        return [(self.mobjects[0], None)]

    def places_at_end(self):
        return [(self.mobjects[0], self.how)]


def test_an_introduction_and_its_own_placement_at_the_front_are_one_placement() -> None:
    # One placement per node: nothing re-ranks the scene, so a square whose z_index
    # follows a tracker builds.
    from palladion.geometry import Square

    t = M.ValueTracker(0.0, key="t")
    q, h = Square(key="q"), Square(key="h")
    q.node.z_index = t.value
    s = TL.Scene(fps=30)
    s.add(q, t)
    s.timeline = TL.Sequential(TL.Wait(1), IntroduceAt(h, "front"))
    s.to_wire()


def test_an_introduction_placed_at_the_back_keeps_the_back() -> None:
    from palladion.geometry import Square

    x, h = Square(key="x"), Square(key="h")
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), IntroduceAt(h, "back"), TL.Wait(1))
    model = Model(s.to_wire())
    (x0, xs), (h0, hs) = z_writes(model, "x"), z_writes(model, "h")
    assert (hs[-1] if hs else h0) < (xs[-1] if xs else x0)


def test_a_clean_up_of_a_node_drawn_inside_an_owner_leaves_it_in_its_owners_place() -> None:
    # A named difference: Manim's `scene.add(part)` draws it again on top of everything;
    # here it keeps its owner's place, and nothing moves.
    from palladion.geometry import Square

    a, b, c = Square(key="a"), Square(key="b"), Square(key="c")
    w = M.InWorld(M.VGroup(a, b), key="w")
    s = TL.Scene(fps=30)
    s.add(w, c)
    s.timeline = TL.Sequential(TL.Wait(1), CleanUp(a, "front"), TL.Wait(1))
    model = Model(s.to_wire())
    assert all(model.clips(model.node(k), P.PaintRank) == [] for k in ("a", "b", "c", "w"))


class FadeLike(Animation):
    """Stands for V5's FadeTransform (`morph/fade.py`): the source leaves, the target comes
    on at the end, and the clean-up re-adds the target there."""

    def __init__(self, source, target, **kw):
        super().__init__(source, target, run_time=1, **kw)
        self.source, self.target = source, target

    def introduces_at_end(self):
        return [(self.target, None)]

    def places_at_end(self):
        return [(self.target, "front")]

    def removes(self):
        return [self.source]


class MatchingLike(FadeLike):
    """Stands for V5's TransformMatchingShapes (`morph/matching.py`): the same hooks."""


def _no_z_clips(model) -> bool:
    return all(not model.clips(i, P.PaintRank) for i in range(model.comp.NodesLength()))


def _fake_tex():
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    return using_measure_provider(FakeStructures())


MORPHS = [FadeLike, MatchingLike]


@pytest.mark.parametrize("Morph", MORPHS)
def test_fade_a_shape_into_a_part_of_an_equation_not_on_screen(Morph) -> None:
    from palladion.geometry import Square
    from palladion.tex import MathTex

    with _fake_tex():
        a, c = Square(key="a"), Square(key="c")
        eq = MathTex("a", "+", "b", key="eq")
        s = TL.Scene(fps=30)
        s.add(a, c)
        s.timeline = TL.Sequential(Morph(a, eq[2]), TL.Wait(1))
        assert _no_z_clips(Model(s.to_wire()))


@pytest.mark.parametrize("Morph", MORPHS)
def test_fade_a_shape_into_a_part_of_an_equation_on_screen(Morph) -> None:
    from palladion.geometry import Square
    from palladion.tex import MathTex

    with _fake_tex():
        a, c = Square(key="a"), Square(key="c")
        eq = MathTex("a", "+", "b", key="eq")
        s = TL.Scene(fps=30)
        s.add(eq, a, c)
        s.timeline = TL.Sequential(Morph(a, eq[2]), TL.Wait(1))
        model = Model(s.to_wire())
    assert _no_z_clips(model) and root_order(s)[:1] == ["eq"]  # the part keeps the equation's place


@pytest.mark.parametrize("Morph", MORPHS)
def test_fade_a_shape_into_an_axis_of_axes_on_screen(Morph) -> None:
    from palladion.geometry import Square
    from palladion.plot import Axes

    ax = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    a, c = Square(key="a"), Square(key="c")
    s = TL.Scene(fps=30)
    s.add(ax, a, c)
    s.timeline = TL.Sequential(Morph(a, ax.get_x_axis()), TL.Wait(1))
    assert _no_z_clips(Model(s.to_wire()))


@pytest.mark.parametrize("Morph", MORPHS)
def test_fade_a_shape_into_an_item_of_a_row_on_screen(Morph) -> None:
    from palladion.geometry import Square
    from palladion.layout import Flex

    x, y = Square(key="x"), Square(key="y")
    row = Flex(x, y, key="row")
    a, c = Square(key="a"), Square(key="c")
    s = TL.Scene(fps=30)
    s.add(row, a, c)
    s.timeline = TL.Sequential(Morph(a, y), TL.Wait(1))
    assert _no_z_clips(Model(s.to_wire()))


@pytest.mark.parametrize("Morph", MORPHS)
def test_fade_a_shape_into_a_member_of_a_world_card_on_screen(Morph) -> None:
    from palladion.geometry import Square

    x, y = Square(key="x"), Square(key="y")
    w = M.InWorld(M.VGroup(x, y), key="w")
    a, c = Square(key="a"), Square(key="c")
    s = TL.Scene(fps=30)
    s.add(w, a, c)
    s.timeline = TL.Sequential(Morph(a, y), TL.Wait(1))
    assert _no_z_clips(Model(s.to_wire()))


def test_a_clean_up_of_a_node_taken_off_screen_before_places_nothing() -> None:
    from palladion.geometry import Square

    a, c = Square(key="a"), Square(key="c")
    s = TL.Scene(fps=30)
    s.add(a, c)
    s.timeline = TL.Sequential(Hide(a), CleanUp(a, "front"), TL.Wait(1))
    assert _no_z_clips(Model(s.to_wire()))


def test_a_successions_own_clean_up_places_at_its_end() -> None:
    from palladion.geometry import Square

    class Lifting(TL.Succession):
        def places_at_end(self):
            return [(x, "front")]

    x, y = Square(side_length=2, key="x"), Square(side_length=2, key="y").shift([0.5, 0.5, 0])
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Sequential(Lifting(Show(x), Show(y)), TL.Wait(1))
    model = Model(s.to_wire())
    (x0, xs), (y0, ys) = z_writes(model, "x"), z_writes(model, "y")
    assert xs and xs[-1] > (ys[-1] if ys else y0)


def test_a_successions_clean_up_comes_in_member_order_within_its_groups() -> None:
    # The group cleans its members up in order: a's, then the Succession's (b's), so b
    # ends on top.
    from palladion.geometry import Square

    a, b = Square(side_length=2, key="a"), Square(side_length=2, key="b").shift([0.5, 0.5, 0])
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.AnimationGroup(CleanUp(a, "front"), TL.Succession(CleanUp(b, "front"))),
                               TL.Wait(1))
    model = Model(s.to_wire())
    (a0, as_), (b0, bs) = z_writes(model, "a"), z_writes(model, "b")
    assert (bs[-1] if bs else b0) > (as_[-1] if as_ else a0)


def test_a_replacement_in_a_succession_of_what_its_group_brings_on_at_its_end_is_refused() -> None:
    a, b, c, m1, m2 = (subject(k) for k in ("a", "b", "c", "m1", "m2"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.AnimationGroup(ReplacementTransformish(a, b, m1),
                                   TL.Succession(ReplacementTransformish(b, c, m2)))
    with pytest.raises(NotImplementedError, match="Sequential"):
        s.to_wire()


class IntroduceTwo(Animation):
    """Brings two off-screen nodes on at its end, then places the first at the front."""

    def __init__(self, x, y, **kw):
        super().__init__(x, y, run_time=1, **kw)

    def introduces_at_end(self):
        return [(m, None) for m in self.mobjects]

    def places_at_end(self):
        return [(self.mobjects[0], "front")]


def test_a_placement_folded_into_its_introduction_takes_the_later_place() -> None:
    from palladion.geometry import Square

    x, y, q = Square(key="x"), Square(key="y"), Square(key="q")
    s = TL.Scene(fps=30)
    s.add(q)
    s.timeline = TL.Sequential(Hide(q), Show(q), IntroduceTwo(x, y), TL.Wait(1))  # q placed twice: ranks are written
    model = Model(s.to_wire())
    (x0, xs), (y0, ys) = z_writes(model, "x"), z_writes(model, "y")
    assert (xs[-1] if xs else x0) > (ys[-1] if ys else y0)


class ReplaceThenFront(Animation):
    """Brings `handle` on in `source`'s slot, then places it at the front, both at its start."""

    def __init__(self, handle, source, **kw):
        super().__init__(handle, run_time=1, **kw)
        self.handle, self.source = handle, source

    def introduces(self):
        return []

    def replaces(self):
        return [(self.handle, self.source)]

    def places(self):
        return [(self.handle, "front")]


def test_a_placement_folded_into_a_replacement_drops_the_sources_slot() -> None:
    a, b, c = subject("a"), subject("b"), subject("c")
    s = TL.Scene(fps=30)
    s.add(a, c)
    s.timeline = TL.Sequential(ReplaceThenFront(b, a), TL.Wait(1))
    model = Model(s.to_wire())
    order = root_order(s)
    rank = {k: (z_writes(model, k)[1][-1] if z_writes(model, k)[1] else z_writes(model, k)[0]) for k in order}
    assert sorted(order, key=lambda k: (rank[k], order.index(k)))[-1] == "b"


class BringOnAtEnd(Animation):
    def __init__(self, x, **kw):
        super().__init__(x, run_time=1, **kw)

    def introduces_at_end(self):
        return [(self.mobjects[0], None)]


class RemoveAndLift(CleanUp):
    """Takes its target off at its end and asks to place it at the front there."""

    def removes(self):
        return [self.mobjects[0]]


def test_a_groups_clean_up_lifts_what_an_earlier_member_brings_on_at_its_end() -> None:
    from palladion.geometry import Square

    a, c = Square(key="a"), Square(key="c")
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.AnimationGroup(BringOnAtEnd(a), BringOnAtEnd(c), CleanUp(a, "front")),
                               TL.Wait(1))
    model = Model(s.to_wire())
    (a0, as_), (c0, cs) = z_writes(model, "a"), z_writes(model, "c")
    assert (as_[-1] if as_ else a0) > (cs[-1] if cs else c0)


def test_a_groups_clean_up_does_not_lift_what_it_takes_off_there() -> None:
    from palladion.geometry import Square

    a, b = Square(key="a"), Square(key="b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.AnimationGroup(RemoveAndLift(a, "front"), TL.Wait(1)), TL.Wait(1))
    assert _no_z_clips(Model(s.to_wire()))


def test_a_groups_clean_up_beside_an_introduction_in_another_branch_builds() -> None:
    from palladion.geometry import Square

    a, b = Square(key="a"), Square(key="b")
    s = TL.Scene(fps=30)
    s.add(b)
    s.timeline = TL.Parallel(TL.AnimationGroup(CleanUp(a, "front"), TL.Wait(1)), Show(a))
    s.to_wire()


def test_a_clean_up_lifts_an_owner_a_members_introduction_brought_on() -> None:
    from palladion.geometry import Square

    m, other, z = Square(key="m"), Square(key="other"), Square(key="z")
    w = M.InWorld(M.VGroup(m, other), key="w")
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(Show(m), Show(z), CleanUp(w, "front"), TL.Wait(1))
    model = Model(s.to_wire())
    (w0, ws), (z0, zs) = z_writes(model, "w"), z_writes(model, "z")
    assert (ws[-1] if ws else w0) > (zs[-1] if zs else z0)
    assert model.base.get((model.node("other"), P.Visible)) == (0.0,)  # its other member is not brought on


def test_clean_ups_of_one_node_are_asked_once_each() -> None:
    from palladion.geometry import Square

    def comparisons(n: int) -> int:
        a = Square(key="a")
        s = TL.Scene(fps=30)
        s.add(a)
        items = [x for k in range(n) for x in (Show(a).at(2.0 * k), CleanUp(a, "front").at(2.0 * k + 0.5))]
        s.timeline = TL.Parallel(*items)
        from palladion.timeline import presence

        calls = [0]
        real = presence.PresenceMixin._instant_order

        def counted(self, e, f, **kw):
            calls[0] += 1
            return real(self, e, f, **kw)

        presence.PresenceMixin._instant_order = counted
        try:
            s.to_wire()
        finally:
            presence.PresenceMixin._instant_order = real
        return calls[0]

    small, large = comparisons(12), comparisons(24)
    assert large < 5 * small  # quadratic at most in the node's changes


def painted(color):
    from .test_animate import square

    return square().set_fill(color, opacity=1.0).set_stroke(width=0)


def paint_order(pld_ir, frame: int) -> list[str]:
    """The colours the engine draws at `frame`, bottom first, by their strongest channel."""
    import json
    import struct
    import subprocess

    out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(frame)],
                         capture_output=True, text=True, check=True)
    names = []
    for d in json.loads(out.stdout)["overlay"]["steps"][0]["draws"]:
        c = d["paint"]["value"]["color"]
        rgb = [struct.unpack(">f", bytes.fromhex(c[k].removeprefix("f32:")))[0] for k in "xyz"]
        names.append("rgb"[rgb.index(max(rgb))])
    return names


def z_writes(model, key: str) -> tuple:
    """A node's rank as presence writes it (AD17 stage B': `paint_rank`, the engine's order
    after `z_index`): its base value and each step's value; no rank is ever folded into
    `z_index`."""
    i = model.node(key)
    assert not model.clips(i, P.ZIndex)
    return model.base.get((i, P.PaintRank), (0.0,))[0], [c.end[0] for c in model.clips(i, P.PaintRank)]


def test_a_node_that_comes_back_writes_its_rank_at_that_instant() -> None:
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Wait(1), Hide(x), Show(x))
    model = Model(s.to_wire())
    (x0, xs), (y0, ys) = z_writes(model, "x"), z_writes(model, "y")
    assert x0 < y0 and ys == [] and len(xs) == 1 and x0 < xs[0] < y0
    assert x.z_index == 0  # the handle reads back what its author wrote


def test_introducing_what_is_on_screen_keeps_its_paint_place() -> None:
    """Manim's `_setup_scene` adds an introducer's mobject only when it is not in the scene,
    so an introduction of what is on screen moves nothing; one of what is off screen
    (never added, or removed before it) places it at the top."""
    from palladion.animation import FadeIn
    from palladion.geometry import Square

    a, b = Square(side_length=2, key="a"), Square(side_length=2, key="b").shift([0.5, 0.5, 0])
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.Wait(1 / 30), FadeIn(a), TL.Wait(1 / 30))
    model = Model(s.to_wire())
    assert root_order(s) == ["a", "b"]
    assert z_writes(model, "a") == (0.0, []) and z_writes(model, "b") == (0.0, [])  # a below b at every frame
    x, y, z = subject("x"), subject("y"), subject("z")
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Wait(1), Show(z), Show(x), Show(z), TL.Wait(1))
    model = Model(s.to_wire())
    assert root_order(s) == ["x", "y", "z"] and all(z_writes(model, k)[1] == [] for k in "xyz")


def test_a_members_introduction_is_ordered_before_its_groups_cleanup() -> None:
    """A Succession's removal sits on its end, which no member's start can follow: x, on
    screen from the start, is introduced by the first member and keeps its place."""
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Succession(Show(x), Hide(x))
    model = Model(s.to_wire())
    assert root_order(s) == ["x", "y"] and z_writes(model, "x") == (0.0, []) and z_writes(model, "y") == (0.0, [])


def test_introductions_at_one_instant_are_taken_in_authored_order() -> None:
    """Manim's `begin` of a group's members runs in their order: the third finds x on screen."""
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=30)
    s.timeline = TL.AnimationGroup(Show(x), Show(y), Show(x))
    model = Model(s.to_wire())
    assert root_order(s) == ["x", "y"] and z_writes(model, "x") == (0.0, []) and z_writes(model, "y") == (0.0, [])


def test_repeated_introductions_in_a_sequence_cost_work_linear_in_their_number(monkeypatch) -> None:
    from palladion.timeline import compile as C

    calls = [0]
    before = C.Compiler._before

    def counted(self, a, b):
        calls[0] += 1
        return before(self, a, b)

    monkeypatch.setattr(C.Compiler, "_before", counted)

    def work(n: int, branch: bool) -> int:
        x, y = subject("x"), subject("y")
        s = TL.Scene(fps=30)
        s.add(x, y)
        run = TL.Sequential(*[(Hide if k % 2 == 0 else Show)(x, run_time=1 / 30) for k in range(n)])
        s.timeline = TL.Parallel(Show(x).at(3.0), run) if branch else run  # an unordered branch beside the run
        calls[0] = 0
        s.to_wire()
        return calls[0]

    for branch in (False, True):
        small, large = work(100, branch), work(400, branch)
        assert large <= 5 * small  # linear: 4x the events, about 4x the questions (cubic is 64x)


def test_a_scene_placed_once_writes_no_ranks() -> None:
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.Sequential(Show(y))
    model = Model(s.to_wire())
    assert all((model.node(k), P.PaintRank) not in model.base and not model.clips(model.node(k), P.PaintRank)
               for k in ("x", "y"))


@pytest.mark.parametrize("z", ["expression", "number"])
def test_placing_again_a_node_whose_z_index_is_an_expression_orders_as_its_value(pld_ir, z) -> None:
    """Ranks are written into `paint_rank` (AD17 stage B'), so an expression `z_index` is the
    author's and is never crossed by a rank: the scene builds, and paints as the same
    `z_index` given as a number does."""
    from palladion.theme.colors import BLUE, GREEN, RED

    t = M.ValueTracker(1.0)
    r, g, b = painted(RED), painted(GREEN), painted(BLUE)
    r.node.z_index = t.value if z == "expression" else 1.0
    s = TL.Scene(fps=30)
    s.add(r, g, b, t)
    s.timeline = TL.Sequential(TL.Wait(1), BringToFront(g), TL.Wait(1))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert {f: "".join(paint_order(pld_ir, f)) for f in (15, 45)} == {15: "gbr", 45: "bgr"}


@pytest.mark.parametrize("case", ["again", "after removal", "z_index", "to back", "order in time", "batch to back",
                                  "timed placements", "morph hand-off", "morph before its source",
                                  "morph before its source, placed once", "foreground"])
def test_the_engine_paints_in_the_order_of_latest_placement(pld_ir, case) -> None:
    from palladion.theme.colors import BLUE, GREEN, RED

    r, g, b = painted(RED), painted(GREEN), painted(BLUE)
    s = TL.Scene(fps=30)
    if case == "again":  # introducing what is on screen keeps its place (Manim's `_setup_scene`)
        s.add(r, g)
        s.timeline = TL.Sequential(TL.Wait(1), Show(r), TL.Wait(1))
        want = {15: "rg", 29: "rg", 30: "rg", 45: "rg"}
    elif case == "after removal":
        s.add(r, g)
        s.timeline = TL.Sequential(TL.Wait(1), Hide(r), Show(r), TL.Wait(1))
        want = {15: "rg", 45: "rg", 60: "rg", 75: "rg"}  # back under what lay over it and is there still
    elif case == "z_index":  # z_index sorts first, whatever the placements
        b.set_z_index(-1)
        s.add(r, g, b)
        s.timeline = TL.Sequential(TL.Wait(1), Hide(r), Show(r), Hide(b), Show(b), TL.Wait(1))
        want = {15: "brg", 75: "brg", 135: "brg"}
    elif case == "to back":
        s.add(r, g, b)
        s.timeline = TL.Sequential(TL.Wait(1), BringToBack(b), TL.Wait(1), Show(b), TL.Wait(1))
        want = {15: "rgb", 30: "brg", 45: "brg", 75: "brg"}  # an introduction of what is on screen: no move
    elif case == "order in time":  # what comes on later lies on top, wherever the tree has it
        s.add(b)
        s.timeline = TL.Sequential(TL.Parallel(Show(r).at(2.0), Show(g).at(1.0)), TL.Wait(1))
        want = {15: "b", 45: "bg", 75: "bgr"}
    elif case == "batch to back":  # Manim prepends the batch in its order
        s.add(r, g, b)
        s.timeline = TL.Sequential(TL.Wait(1), BringToBack(g, b), TL.Wait(1))
        want = {15: "rgb", 45: "gbr"}
    elif case == "timed placements":  # each in its time, whatever the order the tree has them in
        s.add(g, b)
        s.timeline = TL.Parallel(BringToFront(r).at(3.0), BringToFront(g).at(2.0), Show(r).at(1.0))
        want = {15: "gb", 45: "gbr", 75: "brg", 105: "bgr"}
    elif case == "morph before its source":  # g takes r's slot, whatever the order the tree visits them in
        s.add(b)
        s.timeline = TL.Parallel(Morphish(r, g).at(3.0), Show(b).at(2.0), Show(r).at(1.0))
        want = {15: "b", 45: "br", 75: "br", 135: "bg"}
    elif case == "morph before its source, placed once":  # no ranks: the root's order says it
        s.add(b)
        s.timeline = TL.Parallel(Morphish(r, g).at(3.0), Show(r).at(1.0))
        want = {15: "b", 45: "br", 135: "bg"}
    elif case == "foreground":  # r stays above g placed again, and above b introduced
        s.add(g)
        s.add_foreground_mobjects(r)
        s.timeline = TL.Sequential(TL.Wait(1), Show(g), Show(b), TL.Wait(1))
        want = {15: "gr", 45: "gr", 75: "gbr"}
    else:  # g takes r's place at the hand-off (2 s); r comes back (at 5 s) under b, which lay over it
        s.add(r, b)
        s.timeline = TL.Parallel(Show(r).at(5.0), Morphish(r, g).at(1.0))
        want = {15: "rb", 75: "gb", 165: "grb"}
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert {f: "".join(paint_order(pld_ir, f)) for f in want} == want
    assert b.z_index == (-1 if case == "z_index" else 0)


@pytest.mark.parametrize("fg", ["placed before", "placed again"])
def test_a_foreground_mobject_stays_above_ranked_nodes_of_its_z_index(pld_ir, fg) -> None:
    """A foreground mobject paints above the rest of its `z_index` (Manim's foreground list)
    whatever presence ranks below it: its `paint_rank` is above every rank of the nodes that
    are not foreground (AD17 stage B'), whether it is placed again itself or not."""
    from palladion.theme.colors import BLUE, GREEN, RED

    r, g, b = painted(RED), painted(GREEN), painted(BLUE)
    s = TL.Scene(fps=30)
    s.add(g, b)
    s.add_foreground_mobjects(r)
    again = (Hide(r), Show(r)) if fg == "placed again" else ()
    s.timeline = TL.Sequential(TL.Wait(1), BringToFront(g), *again, TL.Wait(1))
    model = Model(s.to_wire())
    assert any(model.clips(i, P.PaintRank) for i in range(model.comp.NodesLength()))  # ranks are written
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    end = 105 if again else 45
    assert {f: "".join(paint_order(pld_ir, f)) for f in (15, end)} == {15: "gbr", end: "bgr"}


def test_until_stretches_elastic_content_to_its_point(pld_ir) -> None:
    from palladion.animation import SpringTo

    a = M.Mobject(CorePath([0, 1, 1, 1, 4], [(0, 0), (1, 0), (1, 1), (0, 1)], key="a"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=(1.0, None),
                                        key="S").until(2.5))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    spans = {label: (x, y) for label, x, y in pld_ir.spans()}
    assert spans["S"] == (0, 75)


def test_introductions_at_one_pinned_instant_write_one_step() -> None:
    a = subject("a")
    s = TL.Scene(fps=30)
    s.timeline = TL.Parallel(Show(a).at(1.0), Show(a).at(1.0))
    model = Model(s.to_wire())
    assert len(model.clips(model.node("a"), P.Visible)) == 1


def test_introductions_at_one_frame_spelled_differently_write_one_step() -> None:
    a = subject("a")
    s = TL.Scene(fps=30)
    s.timeline = TL.Parallel(Show(a).at(1), Show(a).at(1.0))
    model = Model(s.to_wire())
    assert len(model.clips(model.node("a"), P.Visible)) == 1


def test_introductions_pinned_to_two_items_ends_write_two_steps() -> None:
    a = subject("a")
    x, y = TL.Wait(0).at(1.0), TL.Wait(0).at(3.0)
    s = TL.Scene(fps=30)
    s.timeline = TL.Parallel(x, y, Show(a).at(y.end), Show(a).at(x.end))
    model = Model(s.to_wire())
    assert len(model.clips(model.node("a"), P.Visible)) == 2


def test_overlapping_introductions_of_a_node_that_is_removed_build(pld_ir) -> None:
    from .test_animate import square

    a = square()
    s = TL.Scene(fps=30)
    s.timeline = TL.Parallel(Show(a), Show(a).at(0.5), Hide(a, run_time=2))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert [len(pld_ir.entities(f)) for f in (0, 20, 59, 60, 70)] == [1, 1, 1, 0, 0]


def test_a_removal_inside_a_long_introduction_hides_the_node(pld_ir) -> None:
    from .test_animate import square

    a = square()
    s = TL.Scene(fps=30)
    s.timeline = TL.Parallel(Show(a, run_time=3), Hide(a, run_time=2))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert [len(pld_ir.entities(f)) for f in (0, 59, 60, 89, 95)] == [1, 1, 0, 0, 0]


def _scene_for_bytes():
    from palladion.animation import FadeIn

    t = M.ValueTracker(0)
    a, b = subject("a"), subject("b")
    a.node.visible = t.get_value() > 0.5
    s = TL.Scene(fps=30)
    s.add(b)
    s.timeline = TL.Sequential(FadeIn(a), Hide(b).at(2.0), t.animate.set_value(1), Show(b).at(5.0))
    return s


def test_the_wire_is_the_same_whichever_line_asks_for_it() -> None:
    s = _scene_for_bytes()
    first = s.to_wire()
    second = s.to_wire()  # another line
    assert first == second
    assert _scene_for_bytes().to_wire() == first


def test_a_succession_nested_in_groups_is_placed_at_its_offset(pld_ir) -> None:
    from palladion.theme import constants as C

    from .test_animate import square

    x, sq = subject("x"), square()
    sq.node.key = "sq"
    s = TL.Scene(fps=30)
    s.add(x, sq)
    inner = TL.AnimationGroup(TL.Wait(0.5), TL.Succession(sq.animate.shift(C.RIGHT), key="S"), lag_ratio=1)
    s.timeline = TL.AnimationGroup(Write(x, 1), inner, lag_ratio=1)
    model = Model(s.to_wire())
    assert model.clips(model.node("sq"), P.Translation), "the nested Succession wrote nothing"
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    assert ("S", 45, 75) in pld_ir.spans()  # 1 s of x, then 0.5 s of the inner wait


def test_a_succession_two_groups_deep_is_not_dropped() -> None:
    from palladion.theme import constants as C

    from .test_animate import square

    sq = square()
    sq.node.key = "sq"
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.AnimationGroup(TL.AnimationGroup(TL.Succession(sq.animate.shift(C.RIGHT))))
    model = Model(s.to_wire())
    assert model.clips(model.node("sq"), P.Translation)


def test_a_succession_runs_its_declared_time_on_one_clock() -> None:
    s = TL.Scene(fps=30)
    s.timeline = TL.Succession(*(TL.Wait(1, key=f"w{i}") for i in range(7)), run_time=1)
    model = Model(s.to_wire())
    t = model.comp.Timing()
    frames = [t.Intervals(model.labels.index(f"w{i}")).Preferred() * 30 // 705_600_000 for i in range(7)]
    assert sum(frames) == 30 and frames == [5, 4, 4, 5, 4, 4, 4]  # from frame ceil(30 k / 7)


def test_a_member_that_reads_live_state_and_ends_before_its_group_is_refused() -> None:
    from palladion.theme import constants as C

    from .test_animate import square

    t = M.ValueTracker(0)
    sq, other = square(), square(at=(3.0, 0.0))
    s = TL.Scene(fps=30)
    s.add(sq, other)
    s.timeline = TL.AnimationGroup(sq.animate.set_fill(opacity=t.value), other.animate(run_time=2).shift(C.UP))
    with pytest.raises(NotImplementedError, match="reads live"):
        s.to_wire()


def test_a_live_writer_whose_group_rate_leaves_its_window_is_refused() -> None:
    from .test_animate import square

    t = M.ValueTracker(0)
    sq = square()
    s = TL.Scene(fps=30)
    s.add(sq)
    group = TL.AnimationGroup(sq.animate(rate_func=linear).set_fill(opacity=t.value), rate_func=lambda p: 2 * p)
    s.timeline = TL.Parallel(group, t.animate.set_value(1))
    with pytest.raises(NotImplementedError, match="reads live"):
        s.to_wire()


class Clock(Animation):
    """A member that writes the scene's time to its subjects' opacity."""

    def changes(self):
        from palladion import expr as X

        return [Change(n, "opacity", lambda p, cur: (X.time() + 0 * p,)) for n in self.subjects()]


def test_a_member_that_reads_the_scene_time_and_ends_before_its_group_is_refused() -> None:
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.AnimationGroup(Clock(x, run_time=1), Write(y, 1, run_time=2))
    with pytest.raises(NotImplementedError, match="reads live"):
        s.to_wire()


def test_a_delayed_member_that_reads_live_state_is_refused() -> None:
    # before its window Manim holds what its begin() wrote at the group's start; a clip
    # of the group would follow the tracker there
    from .test_animate import square

    t = M.ValueTracker(0)
    sq, y = square(), subject("y")
    s = TL.Scene(fps=30)
    s.add(sq, y)
    s.timeline = TL.LaggedStart(Write(y, 1), sq.animate.set_fill(opacity=t.value), lag_ratio=0.5)
    with pytest.raises(NotImplementedError, match="reads live"):
        s.to_wire()


def test_a_succession_member_of_a_tenth_of_a_second_is_its_own_leaf() -> None:
    from palladion.animation import FadeIn

    a, b = subject("a"), subject("b")
    s = TL.Scene(fps=30)
    s.timeline = TL.Succession(FadeIn(a, run_time=0.1), FadeIn(b, run_time=0.1))
    model = Model(s.to_wire())
    assert [c.kind for c in model.clips(model.node("a"), P.Opacity)] == ["tween"]


def test_succession_boundaries_are_found_in_the_emitters_flicks() -> None:
    from palladion.animation import SpringTo

    a = M.Mobject(CorePath([0, 1, 1, 1, 4], [(0, 0), (1, 0), (1, 1), (0, 1)], key="a"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Succession(SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=0.1, key="sp"),
                               TL.Wait(1, key="w"))
    model = Model(s.to_wire())  # a spring is its own leaf only where the boundary is its run time
    t = model.comp.Timing()
    assert [t.Intervals(model.labels.index(k)).Preferred() * 30 // 705_600_000 for k in ("sp", "w")] == [3, 30]


def test_a_succession_too_long_for_the_engine_is_refused_before_it_is_sampled() -> None:
    import time

    s = TL.Scene(fps=30)
    s.timeline = TL.Succession(TL.Wait(1), TL.Wait(1), run_time=5e5)  # past the engine's 2^48 Flicks
    t0 = time.perf_counter()
    with pytest.raises(ValueError, match="longer than"):
        s.to_wire()
    assert time.perf_counter() - t0 < 1.0


def test_a_long_succession_finds_its_hand_offs_without_a_table_of_its_frames() -> None:
    import tracemalloc

    s = TL.Scene(fps=60)
    s.timeline = TL.Succession(TL.Wait(1, key="w0"), TL.Wait(2, key="w1"), run_time=3e5)  # 1.8e7 frames
    tracemalloc.start()
    model = Model(s.to_wire())
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    assert peak < 50e6
    t = model.comp.Timing()
    assert t.Intervals(model.labels.index("w0")).Preferred() == 6_000_000 * 705_600_000 // 60


def test_restructuring_reads_the_kernels_members_not_a_classs_declaring_list() -> None:
    class Declaring(M.Group):
        """A class whose public `submobjects` declares on demand (as a lazy equation's
        does, asking a provider): the scene's own walks read the kernel's list."""

        @property
        def submobjects(self):
            raise RuntimeError("declares its members: asks a provider")

        @submobjects.setter
        def submobjects(self, value):
            M.Group.submobjects.fset(self, value)

    a, b, c, d = (subject(k) for k in ("a", "b", "c", "d"))
    s = TL.Scene(fps=30)
    s.add(Declaring(a, b, c), d)
    s.remove(a)  # the collection dissolves into its other members, in its place
    assert root_order(s) == ["b", "c", "d"]
    s.add_foreground_mobjects(Declaring(b, c))
    s.bring_to_back(c)
    assert root_order(s) == ["c", "d", "b"]


# -- a replacement at an item's start (`Animation.replaces`: a morph node in its source's slot) --------
class Replace(Animation):
    """At its start `source` goes off screen and `handle` comes on in its paint slot."""

    def __init__(self, handle, source, **kw):
        super().__init__(source, handle, **kw)
        self.handle, self.source = handle, source

    def replaces(self):
        return [(self.handle, self.source)]


class ReplacementTransformish(Animation):
    """Stands for V5's `ReplacementTransform`: `morph` replaces `source` at the start, `target`
    takes the morph's slot at the end, and the morph leaves."""

    def __init__(self, source, target, morph, **kw):
        super().__init__(source, target, morph, **kw)
        self.source, self.target, self.morph = source, target, morph

    def replaces(self):
        return [(self.morph, self.source)]

    def introduces_at_end(self):
        return [(self.target, self.morph)]

    def removes(self):
        return [self.morph]


class ReplaceFamily(Animation):
    """At its start `source` goes off screen and each of `targets` comes on in its slot (a
    family morph: one morph node per part of the target)."""

    def __init__(self, source, *targets, **kw):
        super().__init__(source, *targets, **kw)
        self.source, self.targets = source, targets

    def replaces(self):
        return [(t, self.source) for t in self.targets]


def test_several_targets_of_one_source_keep_their_order_in_its_slot() -> None:
    from .test_animate import square

    src, below, above, *targets = (square() for _ in range(6))
    for h, key in zip((src, below, above, *targets), ("src", "below", "above", "t1", "t2", "t3"), strict=True):
        h.node.key = key
    s = TL.Scene(fps=30)
    s.add(below, src, above)
    s.timeline = TL.Sequential(TL.Wait(1), ReplaceFamily(src, *targets), TL.Wait(1))
    order = root_order(s)
    assert [k for k in order if k != "src"] == ["below", "t1", "t2", "t3", "above"]


def test_a_family_target_already_on_screen_keeps_the_replacements_order() -> None:
    from .test_animate import square

    src, old, new = (square() for _ in range(3))
    for h, key in zip((src, old, new), ("src", "old", "new"), strict=True):
        h.node.key = key
    s = TL.Scene(fps=30)
    s.add(src, old)
    s.timeline = TL.Sequential(TL.Wait(1), ReplaceFamily(src, new, old), TL.Wait(1))
    assert [k for k in root_order(s) if k != "src"] == ["new", "old"]


@pytest.mark.parametrize("case", ["replace", "then introduce the source", "then introduce the handle",
                                  "the handle on screen", "in a group"])
def test_a_replacement_takes_the_sources_slot_at_the_start(pld_ir, case) -> None:
    from palladion.theme.colors import BLUE, GREEN, RED

    r, g, b = painted(RED), painted(GREEN), painted(BLUE)
    s = TL.Scene(fps=30)
    if case == "replace":  # g takes r's slot, below b; r leaves at the start
        s.add(r, b)
        s.timeline = TL.Sequential(TL.Wait(1), Replace(g, r), TL.Wait(1))
        want = {15: "rb", 30: "gb", 45: "gb", 75: "gb"}
    elif case == "then introduce the source":  # r comes back under b, which lay over it
        s.add(r, b)
        s.timeline = TL.Sequential(TL.Wait(1), Replace(g, r), Show(r), TL.Wait(1))
        want = {15: "rb", 45: "gb", 75: "grb"}
    elif case == "then introduce the handle":  # g is on screen in r's slot: its introduction keeps it
        s.add(r, b)
        s.timeline = TL.Sequential(TL.Wait(1), Replace(g, r), Show(g), TL.Wait(1))
        want = {15: "rb", 45: "gb", 75: "gb"}
    elif case == "the handle on screen":  # Manim's `Scene.replace`: b moves into r's slot
        s.add(r, g, b)
        s.timeline = TL.Sequential(TL.Wait(1), Replace(b, r), TL.Wait(1))
        want = {15: "rgb", 45: "bg", 75: "bg"}
    else:  # forwarded by a group
        s.add(r, b)
        s.timeline = TL.Sequential(TL.Wait(1), TL.AnimationGroup(Replace(g, r), TL.Wait(1)), TL.Wait(1))
        want = {15: "rb", 45: "gb", 75: "gb"}
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert {f: "".join(paint_order(pld_ir, f)) for f in want} == want


@pytest.mark.parametrize("sequence", [TL.Sequential, TL.Succession])
def test_a_chain_uses_the_first_target_at_the_second_morphs_start(sequence, pld_ir) -> None:
    h = keyed(a=None, b=None, c=None, m1=None, m2=None)
    s = TL.Scene(fps=30)
    s.add(h["a"])
    s.timeline = TL.Sequential(sequence(ReplacementTransformish(h["a"], h["b"], h["m1"]),
                                        ReplacementTransformish(h["b"], h["c"], h["m2"])), TL.Wait(1))
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    assert [drawn_keys(pld_ir, f) for f in (29, 30, 60)] == [["m1"], ["m2"], ["c"]]


def test_introductions_of_a_parallels_members_at_one_instant_are_taken_in_authored_order() -> None:
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=30)
    s.timeline = TL.Parallel(Show(x), Show(y), Show(x))
    model = Model(s.to_wire())
    assert root_order(s) == ["x", "y"] and z_writes(model, "x") == (0.0, []) and z_writes(model, "y") == (0.0, [])


def test_a_replacement_right_after_a_succession_that_introduces_its_source_builds(pld_ir) -> None:
    a, b, c, m1, m2 = (subject(k) for k in ("a", "b", "c", "m1", "m2"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(TL.Succession(ReplacementTransformish(a, b, m1)), ReplacementTransformish(b, c, m2))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def drawn_keys(pld_ir, frame: int) -> list:
    """The keys of the nodes the engine draws at `frame`, bottom first."""
    import json
    import subprocess

    def run(*args):
        return json.loads(subprocess.run([pld_ir.exe, *args], capture_output=True, text=True, check=True).stdout)

    d = run("dump", str(pld_ir.tmp / "scene.pldn"))
    keys = [d["composition"]["nodes"][e["node"]].get("key") for e in d["entities"]]
    steps = run("snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(frame))["overlay"]["steps"]
    return [keys[x["entity"]] for st in steps for x in st.get("draws", [])]


def keyed(**colors) -> dict:
    """Painted squares keyed by name, each of its colour (None: red)."""
    from palladion.theme.colors import RED

    out = {}
    for key, color in colors.items():
        out[key] = painted(RED if color is None else color)
        out[key].node.key = key
    return out


@pytest.mark.parametrize("case", ["replace", "replacement transform"])
def test_a_replacement_of_a_node_drawn_inside_an_owner_takes_the_owners_slot(pld_ir, case) -> None:
    """The handle is painted directly above the owner the source is drawn in (Manim's
    `Scene.replace` finds no top-level slot for a part; here the owner's stands for it), the
    part leaves at the start, and the owner and its other members stay drawn."""
    from palladion.core import Group as CoreGroup
    from palladion.theme.colors import BLUE, GREEN, RED, YELLOW

    h = keyed(below=BLUE, src=RED, sib=GREEN, above=YELLOW, m=RED, tgt=GREEN)
    owner = M.Owner(CoreGroup(key="o"), h["src"], h["sib"])
    s = TL.Scene(fps=30)
    s.add(h["below"], owner, h["above"])
    if case == "replace":
        s.timeline = TL.Sequential(TL.Wait(1), Replace(h["m"], h["src"]), TL.Wait(1))
        last = "m"
    else:  # the target keeps the morph's slot once the morph leaves
        s.timeline = TL.Sequential(TL.Wait(1), ReplacementTransformish(h["src"], h["tgt"], h["m"]), TL.Wait(1))
        last = "tgt"
    model = Model(s.to_wire())
    assert model.clips(model.node("o"), P.Visible) == []  # the owner's presence is untouched
    assert model.clips(model.node("sib"), P.Visible) == []
    assert model.clips(model.node("src"), P.Visible) != []  # the part leaves through its own
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    want = {15: ["below", "src", "sib", "above"], 45: ["below", "sib", "m", "above"],
            75: ["below", "sib", last, "above"]}
    assert {f: drawn_keys(pld_ir, f) for f in want} == want


def test_a_sequence_held_past_its_last_child_ends_later_than_the_child(pld_ir) -> None:
    """`until` holds a sequence after its last child: x hides at 1 s and comes back at 3 s."""
    from .test_animate import square

    x = square()
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.Sequential(TL.Sequential(TL.Sequential(Hide(x)).until(3)), Show(x), TL.Wait(1))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert [len(pld_ir.entities(f)) for f in (15, 45, 75, 100)] == [1, 0, 0, 1]


def test_a_replacement_after_a_succession_held_to_a_point_builds(pld_ir) -> None:
    a, b, c, m1, m2 = (subject(k) for k in ("a", "b", "c", "m1", "m2"))
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(TL.Succession(ReplacementTransformish(a, b, m1)).until(1),
                               ReplacementTransformish(b, c, m2))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


@pytest.mark.parametrize("first", ["free", "child"])
def test_a_replacement_of_a_collection_with_a_node_drawn_inside_an_owner_takes_its_first_nodes_slot(
        pld_ir, first) -> None:
    """A collection of a top-level node and a part of an owner: the handle takes the slot of
    the collection's first node, an owner's for a part (`replaces` names one slot, as
    `Scene.replace` does)."""
    from palladion.core import Group as CoreGroup
    from palladion.theme.colors import BLUE, GREEN, RED, YELLOW

    h = keyed(free=RED, mid=BLUE, child=RED, sib=GREEN, above=YELLOW, z=BLUE)
    owner = M.Owner(CoreGroup(key="o"), h["child"], h["sib"])
    s = TL.Scene(fps=30)
    s.add(h["free"], h["mid"], owner, h["above"])
    parts = (h["free"], h["child"]) if first == "free" else (h["child"], h["free"])
    s.timeline = TL.Sequential(TL.Wait(1), Replace(h["z"], M.Group(*parts)), TL.Wait(1))
    model = Model(s.to_wire())
    assert model.clips(model.node("o"), P.Visible) == [] and model.clips(model.node("sib"), P.Visible) == []
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    after = ["z", "mid", "sib", "above"] if first == "free" else ["mid", "sib", "z", "above"]
    assert {f: drawn_keys(pld_ir, f) for f in (15, 45)} == {15: ["free", "mid", "child", "sib", "above"], 45: after}


def test_a_replacement_of_a_node_drawn_inside_an_owner_off_screen_takes_the_owners_slot_as_a_top_level_one() -> None:
    """Off screen, the source's slot is still its owner's, as a top-level source's is its
    own: the handle paints where the owner last stood, not at the top."""
    from palladion.core import Group as CoreGroup

    a, src, sib, b, m = (subject(k) for k in ("a", "src", "sib", "b", "m"))
    owner = M.Owner(CoreGroup(key="o"), src, sib)
    s = TL.Scene(fps=30)
    s.add(a, owner, b)
    s.timeline = TL.Sequential(TL.Wait(1), Hide(owner), Replace(m, src), TL.Wait(1))
    assert root_order(s) == ["a", "o", "m", "b"]


def _owned(*keys, **colors):
    """Keyed painted squares, and an owner `o` over those named in `keys`."""
    from palladion.core import Group as CoreGroup

    h = keyed(**colors)
    return h, M.Owner(CoreGroup(key="o"), *(h[k] for k in keys))


@pytest.mark.parametrize("case", ["z_index", "foreground", "z_index, a change of shape"])
def test_a_replacement_of_a_node_drawn_inside_an_owner_paints_in_the_owners_band(pld_ir, case) -> None:
    """The handle and the target after it take the owner's band among the scene's objects
    (its `z_index`, and whether it is a foreground mobject), not the part's own `z_index`,
    which orders it among the owner's members only: they paint directly above the owner."""
    from palladion.morph import ReplacementTransform
    from palladion.theme.colors import BLUE, GREEN, RED, YELLOW

    h, owner = _owned("src", "sib", u=BLUE, src=RED, sib=GREEN, m=RED, tgt=YELLOW)
    s = TL.Scene(fps=30)
    s.add(owner, h["u"])  # u is above the owner in the root's order; its band puts it below
    if case == "foreground":
        s.add_foreground_mobjects(owner)
    else:
        owner.node.z_index, h["u"].node.z_index = 5, 2
    if case == "z_index, a change of shape":
        s.timeline = TL.Sequential(TL.Wait(1), ReplacementTransform(h["src"], h["tgt"]), TL.Wait(1))
        m = "tgt"
    else:
        s.timeline = TL.Sequential(TL.Wait(1), ReplacementTransformish(h["src"], h["tgt"], h["m"]), TL.Wait(1))
        m = "m"
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    want = {15: ["u", "src", "sib"], 45: ["u", "sib", m], 75: ["u", "sib", "tgt"]}
    assert {f: drawn_keys(pld_ir, f) for f in want} == want


def test_a_morph_of_a_node_drawn_inside_an_owner_never_on_screen_builds(pld_ir) -> None:
    """The owner's tree is kept in the package, off screen, for the change to read its source
    (as a source never on screen is kept at the top level)."""
    from palladion.morph import ReplacementTransform
    from palladion.theme.colors import BLUE, GREEN, RED

    h, owner = _owned("src", "sib", src=RED, sib=GREEN, tgt=BLUE)
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.Wait(1), ReplacementTransform(h["src"], h["tgt"]), TL.Wait(1))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    want = {15: [], 45: ["tgt"], 75: ["tgt"]}
    assert {f: drawn_keys(pld_ir, f) for f in want} == want


@pytest.mark.parametrize("sequence", [TL.Sequential, TL.Succession])
def test_an_owner_introduced_at_a_handoff_does_not_restore_a_replaced_part(sequence, pld_ir) -> None:
    h, owner = _owned("src", "sib", src=None, sib=None, m=None)
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(sequence(IntroduceAt(owner, "front"), Replace(h["m"], h["src"])), TL.Wait(1))
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    for frame in (30, 60):
        assert sorted(drawn_keys(pld_ir, frame)) == ["m", "sib"]


class FadeOwner(Animation):
    """Fades an owner's own node to 0.25 (not its members')."""

    def changes(self):
        return [Change(self.mobjects[0].node, "opacity", lambda p, cur: (1 - 0.75 * p,))]


@pytest.mark.parametrize("case", ["its own opacity", "faded before", "its owner's owner"])
def test_a_replacement_of_a_node_drawn_inside_a_translucent_owner_begins_at_what_is_seen(pld_ir, case) -> None:
    """What replaces the part is drawn among the scene's own objects, without its owners' opacity:
    it begins as the part was seen, and comes to its own opacity as it takes its shape."""
    from palladion.animation import FadeIn
    from palladion.core import Group as CoreGroup
    from palladion.morph import ReplacementTransform

    h, owner = _owned("src", "sib", src=None, sib=None, tgt=None)
    s = TL.Scene(fps=30)
    change = ReplacementTransform(h["src"], h["tgt"])
    if case == "faded before":
        first, start = TL.Sequential(FadeIn(owner), FadeOwner(owner)), 60
    else:
        first, start, owner.node.opacity = TL.Wait(1), 30, 0.25
        if case == "its owner's owner":
            owner.node.opacity = 0.5
            owner = M.Owner(CoreGroup(key="outer"), owner)
            owner.node.opacity = 0.5
        s.add(owner)
    s.timeline = TL.Sequential(first, change, TL.Wait(1))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(start, start + 61):
        assert not ev.visible("src", f) and ev.style("sib", f)[7] == pytest.approx(0.25), f
        assert ev.style("tgt", f)[7] == pytest.approx(0.25 + 0.75 * smooth(min((f - start) / 30, 1))), f


def test_a_replacement_of_a_node_drawn_inside_an_owner_faded_in_to_full_opacity_builds() -> None:
    from palladion.animation import FadeIn

    h, owner = _owned("src", "sib", src=None, sib=None, m=None)
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(FadeIn(owner), Replace(h["m"], h["src"]))
    assert root_order(s) == ["o", "m"]


def test_a_replacement_of_a_node_drawn_on_an_in_world_card_is_refused(pld_ir) -> None:
    """What replaces it is drawn on the screen, the source on the card's plane, which a camera
    places: refused, naming both and the rewrite."""
    from palladion.morph import ReplacementTransform

    h = keyed(src=None, sib=None, tgt=None)
    s = TL.Scene(fps=30)
    s.add(M.InWorld(h["src"], h["sib"], key="card"))
    s.timeline = TL.Sequential(TL.Wait(1), ReplacementTransform(h["src"], h["tgt"]))
    p = pld_ir.build(s)
    assert p.returncode != 0
    for words in ("[tgt]", "[src]", "in-world card InWorld[card]", "on the screen together or on cards in one plane"):
        assert words in p.stderr, p.stderr


def test_hiding_a_part_of_an_owner_never_on_screen_keeps_the_owner_out_of_the_wire() -> None:
    """Only a replacement's source, which a morph's bake reads, brings its owner's tree
    into the package: a removal of a part does not."""
    h, owner = _owned("src", "sib", src=None, sib=None, a=None)
    s = TL.Scene(fps=30)
    s.add(h["a"])
    s.timeline = TL.Sequential(TL.Wait(1), Hide(h["src"]))
    assert root_order(s) == ["a"]


def test_a_part_with_its_own_screen_embedding_on_an_in_world_card_is_replaced(pld_ir) -> None:
    """The nearest explicit embedding decides where a node is drawn (the evaluator's
    rule): a part set to the screen is drawn on the screen, card or not above it."""
    from palladion.core import Camera, Node
    from palladion.morph import ReplacementTransform

    h = keyed(src=None, sib=None, tgt=None)
    h["src"].node.embedding = Node.EMBEDDINGS["screen"]
    card = M.InWorld(h["src"], h["sib"], key="card")
    s = TL.Scene(fps=30)
    s.add(M.Mobject(Camera(key="camera")), card)
    s.timeline = TL.Sequential(TL.Wait(1), ReplacementTransform(h["src"], h["tgt"]))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_a_replacement_of_a_released_member_its_container_brings_back_without_it_builds() -> None:
    """A container's deferred introduction weighs against a part only where it brings the
    part on: a member released from it before stays off."""
    from palladion.layout import Flex

    x, y, z = keyed(x=None, y=None, z=None).values()
    row = Flex(x, y, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.remove(y), Hide(row),
                               TL.Succession(IntroduceAt(row, "front"), Replace(z, y)))
    model = Model(s.to_wire())
    ends = [c.end for c in model.clips(model.node("y"), P.Visible)]
    assert ends and all(e == (0.0,) for e in ends)  # off from the release on: no write brings it back


def half(p):
    return 0.5 * p


def test_a_succession_whose_rate_stops_short_plays_manims_frames() -> None:
    """Manim's Succession under a rate function that never reaches a member: the members
    it reaches play on its clock, the one it stops in stays partial, the rest never begin
    while it plays, and its `finish()` puts every member at its end (Manim 0.20.1, 10 fps:
    pinned here)."""
    from palladion.rate import smooth

    from .test_animate import square

    a, b, c = square(), square(at=(3.0, 0.0)), square(at=(-3.0, 0.0))
    b.set_fill(opacity=0.0)
    s = TL.Scene(fps=10)
    s.add(a, b, c)
    g, keys = _stopped([a.animate(rate_func=smooth).shift(C.RIGHT), b.animate(rate_func=smooth).set_fill(opacity=0.7),
                        c.animate(rate_func=smooth).shift(C.UP)], rate_func=half, run_time=3)
    s.timeline = g
    pl = Played(s, *keys).watch(a, b, c)

    def x_of(h, k):
        return pl.points(h, k).min(axis=0)[0] - pl.points(h, 0).min(axis=0)[0]

    # Manim's: a's shift runs over group time [0, 1], frames 0-20 (group time 1.5 t)
    for k, want in ((5, 0.070103716545108), (10, 0.5), (15, 0.929896283454892), (20, 1.0), (29, 1.0)):
        assert x_of(a, k) == pytest.approx(want, abs=1e-12), k
    for k, want in ((20, 0.0), (25, 0.049072601581576), (29, 0.2631154575786), (30, 0.7)):
        assert pl.prop(b, P.FillOpacity, k)[0] == pytest.approx(want, abs=1e-12), k
    dy = [pl.points(c, k).min(axis=0)[1] - pl.points(c, 0).min(axis=0)[1] for k in (29, 30)]
    assert dy == pytest.approx([0.0, 1.0])  # never begun while it plays; at its end by finish()


def _centres(pl, h, frames) -> list:
    return [tuple((pl.points(h, k).min(axis=0) + pl.points(h, k).max(axis=0))[:2] / 2
                  - (pl.points(h, 0).min(axis=0) + pl.points(h, 0).max(axis=0))[:2] / 2) for k in frames]


@pytest.mark.parametrize("name, moves, kw, want", [
    # the third never begins while it plays; finish() ends the second, then begins and ends the third
    ("unreached", (C.RIGHT, C.UP, 2 * C.LEFT), {"rate_func": half, "run_time": 3},
     {5: (0.070103716545, 0.0), 10: (0.5, 0.0), 20: (1.0, 0.0), 25: (1.0, 0.070103716545),
      29: (1.0, 0.375879225112), 30: (-1.0, 1.0)}),
    # the last stays partial; finish() ends it from where it is
    ("partial", (C.UP, C.RIGHT), {"rate_func": lambda p: 0.6 * p},
     {5: (0.0, 0.114036530089), 10: (0.0, 0.734193421951), 15: (0.0, 0.988553420461), 19: (0.020174188323, 1.0),
      20: (1.0, 1.0)}),
])
def test_members_on_one_object_a_rate_stops_short_of_finish_in_order_as_manims_apply_method(name, moves, kw,
                                                                                            want) -> None:
    """Pinned from Manim 0.20.1's `ApplyMethod` (a target made at its begin, the SDK's
    `.animate`; Manim's own `.animate` makes it when written, AD7's named difference), 10
    fps: centres of one square under shifts in a Succession whose rate never reaches 1."""
    from .test_animate import square

    a = square()
    s = TL.Scene(fps=10)
    s.add(a)
    g, keys = _stopped([a.animate.shift(m) for m in moves], **kw)
    s.timeline = g
    pl = Played(s, *keys).watch(a)
    got = _centres(pl, a, want)
    for (k, w), x in zip(want.items(), got, strict=True):
        assert x == pytest.approx(w, abs=1e-11), (name, k)


def _stopped(members, *, fps=10, **kw):
    for k, m in enumerate(members):
        m.key = f"m{k}"
    g = TL.Succession(*members, **kw)
    return g, [f"m{k}" for k in range(len(members))]


def test_a_member_a_stopped_succession_never_reaches_begins_only_at_its_end() -> None:
    """Pinned Manim 0.20.1, 10 fps: an opaque square stays opaque while a FadeIn of it
    waits third behind two one-second moves under rate p/2 (it begins and finishes when the
    play ends)."""
    from palladion.animation import FadeIn

    from .test_animate import square

    a, b, c = square(), square(at=(0.0, 3.0)), square(at=(0.0, -3.0))
    s = TL.Scene(fps=10)
    s.add(a, b, c)
    g, keys = _stopped([a.animate.shift(C.RIGHT), b.animate.shift(C.RIGHT), FadeIn(c)], rate_func=lambda p: p / 2)
    s.timeline = g
    pl = Played(s, *keys)
    assert [pl.model.value(pl.index(c), P.Opacity, k, pl.spans, unset=(1.0,))[0] for k in (0, 9, 21, 29, 30)] \
        == pytest.approx([1.0] * 5)


def test_a_stopped_succession_suspends_each_member_over_its_own_window() -> None:
    """`a` follows `b`; b moves first, an unrelated object second, a's fill third, rate
    p/2: Manim keeps a's updater running (a at b's x throughout, 0.75 at halfway), and
    the fill lands at the end. No hold of a's translation is written."""
    from .test_suspension import pair, releases

    a, b = pair()
    from .test_animate import square

    d = square(at=(0.0, -3.0))
    s = TL.Scene(fps=10)
    s.add(a, b, d)
    g, _ = _stopped([b.animate.shift(1.5 * C.RIGHT), d.animate.shift(C.RIGHT), a.animate.set_fill(opacity=1.0)],
                    rate_func=lambda p: p / 2)
    s.timeline = g
    assert releases(s, a, P.Translation) == []


def test_a_lagged_succession_whose_rate_stops_short_builds_as_manims() -> None:
    """Pinned Manim 0.20.1, 10 fps: three one-second linear shifts of different dots, lag
    0.5, rate p/4 (members over [0, 1], [0.5, 1.5], [1, 2]): only the first moves, 0.25 at
    halfway, 0.475 at the last frame; finish() puts all three at their ends."""
    from .test_animate import square

    dots = [square(side=0.1, at=(0.0, float(k))) for k in range(3)]
    s = TL.Scene(fps=10)
    s.add(*dots)
    g, keys = _stopped([d.animate(rate_func=linear).shift(C.RIGHT) for d in dots], lag_ratio=0.5,
                       rate_func=lambda p: p / 4)
    s.timeline = g
    pl = Played(s, *keys).watch(*dots)

    def xs(k):
        return [pl.points(d, k).min(axis=0)[0] - pl.points(d, 0).min(axis=0)[0] for d in dots]

    for k, want in ((5, (0.125, 0, 0)), (10, (0.25, 0, 0)), (15, (0.375, 0, 0)), (19, (0.475, 0, 0)),
                    (20, (1, 1, 1))):
        assert xs(k) == pytest.approx(want, abs=1e-12), k


@pytest.mark.parametrize("lag, run_times", [(0, (1, 1, 1)), (0.5, (3, 0.5, 0.5, 1))])
def test_member_finishes_at_one_frame_are_one_step_the_engine_takes(pld_ir, lag, run_times) -> None:
    """Members whose windows close on one frame (a lag of 0; a long member outlasting short
    ones) finish there in member order: one step per property, which the engine's resolver
    orders (never two simultaneous clips of one property)."""
    from .test_animate import square

    a = square()
    s = TL.Scene(fps=10)
    s.add(a)
    moves = [a.animate(run_time=r, rate_func=linear).shift(d) for r, d in zip(run_times, (C.RIGHT, C.UP, 2 * C.LEFT,
                                                                                         C.DOWN), strict=False)]
    for k, m in enumerate(moves):
        m.key = f"m{k}"
    s.timeline = TL.Succession(*moves, lag_ratio=lag)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    if lag == 0:  # Manim's ApplyMethod at 10 fps: the first on the clock, the others finished at its end
        pl = Played(s, *(m.key for m in moves)).watch(a)
        got = [x for c in _centres(pl, a, (5, 9, 10)) for x in c]
        assert got == pytest.approx([0.5, 0.0, 0.9, 0.0, -1.0, 1.0], abs=1e-12)


@pytest.mark.parametrize("kw, frames, want", [
    ({"lag_ratio": 0.5}, (9, 10, 11, 14, 15, 16, 20), [
        (0.988553420461302, 0.0, 0.0), (1.0, 0.35, 0.0), (1.0, 0.513935395365797, 0.0),
        (1.0, 0.691987394322912, 0.0), (1.0, 0.7, 0.5), (1.0, 0.7, 0.734193421951139), (1.0, 0.7, 1.0)]),
    ({"lag_ratio": 0.5, "rate_func": "smooth", "run_time": 3}, (12, 14, 15, 16, 18, 19, 29, 30), [
        (0.579444617669345, 0.0, 0.0), (0.971629552462791, 0.0, 0.0), (1.0, 0.35, 0.0),
        (1.0, 0.592706924404709, 0.0), (1.0, 0.698250605053351, 0.0), (1.0, 0.7, 0.71524607968345),
        (1.0, 0.7, 0.999632137799229), (1.0, 0.7, 1.0)]),
])
def test_a_succession_with_a_lag_below_one_hands_off_as_manims(kw, frames, want) -> None:
    """Manim's Succession plays one member at a time: the next begins when the one before
    ends, at its own lagged progress (a jump), on the group's clock. Pinned from Manim
    0.20.1 at 10 fps: a's shift, b's fill opacity, c's rise."""
    from palladion.rate import smooth

    from .test_animate import square

    a, b, c = square(), square(at=(3.0, 0.0)), square(at=(-3.0, 0.0))
    b.set_fill(opacity=0.0)
    s = TL.Scene(fps=10)
    s.add(a, b, c)
    kw = {**kw, "rate_func": smooth} if kw.get("rate_func") == "smooth" else kw
    members = [a.animate(rate_func=smooth).shift(C.RIGHT), b.animate(rate_func=smooth).set_fill(opacity=0.7),
               c.animate(rate_func=smooth).shift(C.UP)]
    for k, m in enumerate(members):
        m.key = f"m{k}"
    s.timeline = TL.Succession(*members, **kw)
    pl = Played(s, "m0", "m1", "m2").watch(a, b, c)
    for k, w in zip(frames, want, strict=True):
        got = (pl.points(a, k).min(axis=0)[0] - pl.points(a, 0).min(axis=0)[0], pl.prop(b, P.FillOpacity, k)[0],
               pl.points(c, k).min(axis=0)[1] - pl.points(c, 0).min(axis=0)[1])
        assert got == pytest.approx(w, abs=1e-12), k


@pytest.mark.parametrize("lag", [1.5, -0.5])
def test_a_succession_with_a_lag_above_one_or_below_zero_is_refused_naming_its_form(lag) -> None:
    with pytest.raises(NotImplementedError, match="Wait" if lag > 1 else "lag_ratio"):
        TL.Succession(TL.Wait(1), TL.Wait(1), lag_ratio=lag)


def test_folded_runs_of_several_successions_stay_their_own(pld_ir) -> None:
    """Four Successions of three right shifts at lag 0 one after another: each run of
    finishes folds within its own Succession (3, 6, 9, 12 at their ends)."""
    from .test_animate import square

    a = square()
    s = TL.Scene(fps=10)
    s.add(a)
    keys, groups = [], []
    for g in range(4):
        ms = [a.animate(rate_func=linear).shift(C.RIGHT) for _ in range(3)]
        for k, m in enumerate(ms):
            m.key = f"g{g}m{k}"
            keys.append(m.key)
        groups.append(TL.Succession(*ms, lag_ratio=0))
    s.timeline = TL.Sequential(*groups)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, *keys).watch(a)
    assert [x for x, _ in _centres(pl, a, (10, 20, 30, 40))] == pytest.approx([3.0, 6.0, 9.0, 12.0], abs=1e-12)


def test_a_folded_finish_that_reads_what_an_earlier_one_moved_is_refused() -> None:
    # ApplyMethod ends the move_to at 5.5 (its box read after the shift); one step reading the
    # box from before the fold would end at 6.5
    from .test_animate import square

    a = square(at=(0.0, 0.0))
    s = TL.Scene(fps=10)
    s.add(a)
    s.timeline = TL.Succession(TL.Wait(1), a.animate.shift(C.RIGHT), a.animate.move_to((5.5, 0.5, 0.0)),
                               lag_ratio=0)
    with pytest.raises(NotImplementedError, match=r"member 3 .*reads .*captured"):
        s.to_wire()


def test_introductions_folded_on_one_frame_are_one_step(pld_ir) -> None:
    from palladion.animation import FadeIn

    from .test_animate import square

    a = square()
    a.node.key = "a"
    s = TL.Scene(fps=10)
    s.timeline = TL.Succession(TL.Wait(1), FadeIn(a), FadeIn(a), rate_func=lambda p: p / 4)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    model = Model(s.to_wire())
    assert len(model.clips(model.node("a"), P.Visible)) == 1  # one step on screen, at the play's end



def test_a_folded_finish_that_reads_what_a_later_one_moves_is_refused() -> None:
    # the engine captures a step of no length after every step at its instant: Manim's b,
    # begun before a moves, goes to 0.5 (pinned, 0.20.1)
    from .test_animate import square

    a, b = square(at=(0.0, 0.0)), square(at=(0.0, 2.0))
    s = TL.Scene(fps=10)
    s.add(a, b)
    s.timeline = TL.Succession(TL.Wait(1), b.animate.move_to(a), a.animate.shift(C.RIGHT), lag_ratio=0)
    with pytest.raises(NotImplementedError, match=r"member 2 .*reads .*captured"):
        s.to_wire()


class OpacityFromX(Animation):
    """Ends with its subject's opacity at another node's x, read when it starts: a finish
    that reads, where its value does not."""

    def __init__(self, mob, other, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.other = other

    def changes(self):
        x = self.other.node.read("translation", 0, captured=True)
        return [Change(n, "opacity", lambda p, cur: cur, finish=lambda cur: (x,)) for n in self.subjects()]


def test_a_folded_finish_that_reads_captured_state_is_checked_on_its_finish() -> None:
    from .test_animate import square

    a, b = square(), square(at=(0.0, 2.0))
    s = TL.Scene(fps=10)
    s.add(a, b)
    s.timeline = TL.Succession(TL.Wait(1), a.animate.shift(C.RIGHT), OpacityFromX(b, a), lag_ratio=0)
    with pytest.raises(NotImplementedError, match=r"member 3 .*reads .*captured"):
        s.to_wire()


class OpacityWhileX(Animation):
    """Reads another node's x while it plays and ends at a constant: a read its finish,
    which a step of no length writes, does not hold."""

    def __init__(self, mob, other, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.other = other

    def changes(self):
        x = self.other.node.read("translation", 0, captured=True)
        return [Change(n, "opacity", lambda p, cur: (x * (1 - p) + p,), finish=lambda cur: (1.0,))
                for n in self.subjects()]


def test_a_folded_member_that_reads_only_while_it_plays_folds() -> None:
    from .test_animate import square

    a, b = square(), square(at=(0.0, 2.0))
    s = TL.Scene(fps=10)
    s.add(a, b)
    s.timeline = TL.Succession(TL.Wait(1), a.animate.shift(C.RIGHT), OpacityWhileX(b, a), lag_ratio=0)
    s.to_wire()


def test_a_folded_finish_that_reads_its_own_object_is_refused_whatever_the_others_write() -> None:
    # a paint edit then a move_to (which reads the box): refused although paint moves no box
    from .test_animate import square

    a = square()
    s = TL.Scene(fps=10)
    s.add(a)
    s.timeline = TL.Succession(TL.Wait(1), a.animate.set_fill(opacity=0.5), a.animate.move_to((3.0, 0.0, 0.0)),
                               lag_ratio=0)
    with pytest.raises(NotImplementedError, match=r"member 3 .*reads .*captured.*lag_ratio"):
        s.to_wire()


def test_a_cleanup_at_a_folded_frame_comes_after_the_members_introductions(pld_ir) -> None:
    """Manim's Succession cleans its members up when the play ends, after every finish:
    a FadeIn then a remover at one frame leave the object off screen (pinned with FadeOut,
    Manim 0.20.1)."""
    from palladion.animation import FadeIn

    from .test_animate import square

    a = square()
    a.node.key = "a"
    s = TL.Scene(fps=10)
    ms = [TL.Wait(1, key="w"), FadeIn(a, key="in"), Hide(a, key="out")]
    s.timeline = TL.Succession(*ms, lag_ratio=0)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    model = Model(s.to_wire())
    assert [c.end for c in model.clips(model.node("a"), P.Visible)] == [(0.0,)]


class Swap(Animation):
    """Stands for a replacement: at its start the source goes off and the target comes on."""

    def __init__(self, source, target, **kw):
        super().__init__(source, target, **kw)
        self.source, self.target = source, target

    def replaces(self):
        return [(self.target, self.source)]


@pytest.mark.parametrize("kind", [Morphish, Swap])
def test_a_member_shared_by_a_replaced_group_and_its_replacement_stays_on_screen(pld_ir, kind) -> None:
    # one item's removal and introduction of a node at one instant: the removal comes first
    from .test_animate import square

    a, b, c = square(), square(at=(2.0, 0.0)), square(at=(4.0, 0.0))
    for h, k in ((a, "a"), (b, "b"), (c, "c")):
        h.node.key = k
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(kind(M.VGroup(a, b), M.VGroup(b, c), run_time=1, key="m"))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    model = Model(s.to_wire())
    ends = {k: [cl.end for cl in model.clips(model.node(k), P.Visible)][-1:] for k in "abc"}
    assert ends == {"a": [(0.0,)], "b": [(1.0,)], "c": [(1.0,)]}


class Const(Animation):
    """Sets its subjects' opacity to a number."""

    def __init__(self, mob, v: float, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.v = v

    def changes(self):
        return [Change(n, "opacity", lambda p, cur, v=self.v: (v,)) for n in self.subjects()]


class CopyIfZero(Animation):
    """Ends with its subject's opacity at another node's, read captured, only where the
    opacity it starts from is the number 0: a finish whose read only the value before it
    in a fold reaches."""

    def __init__(self, mob, other, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.other = other

    def changes(self):
        y = self.other.node

        def finish(cur):
            if isinstance(cur[0], float) and cur[0] == 0.0:
                return (y.read("opacity", 0, captured=True),)
            return cur

        return [Change(n, "opacity", lambda p, cur: cur, finish=finish) for n in self.subjects()]


def test_a_fold_is_checked_on_the_value_it_emits() -> None:
    x, y = subject("x"), subject("y")
    s = TL.Scene(fps=10)
    s.add(x, y)
    s.timeline = TL.Succession(TL.Wait(1), Const(x, 0.0), CopyIfZero(x, y), Const(y, 0.25), lag_ratio=0)
    with pytest.raises(NotImplementedError, match=r"member 3 \(CopyIfZero\) .*reads .*captured"):
        s.to_wire()


# -- a group with intervals of its own in a Succession that cannot be its own leaf ----------
# These scenes are built for the test. The recorded cases that meet this refusal (gen0271 and
# own0257) reach the owners table's ModelStopped once the remedy is applied, so they cannot
# show that the remedied scene builds.
def _succession_with_group(inner, first: float = 1, **kw):
    """A maker of `Succession(Write(a, run_time=first), inner(), **kw)`'s scene, or, given
    True, of the same members in a Sequential's (the refusal's remedy as worded); each
    scene's objects are new."""

    def scene(seq: bool):
        a, group = subject("a"), inner()
        s = TL.Scene(fps=30)
        s.add(a, *group.mobjects)
        lead = Write(a, 1, run_time=first)
        s.timeline = TL.Sequential(lead, group) if seq else TL.Succession(lead, group, **kw)
        return s, group

    return scene


def _whole_inner():  # a Succession of two 1 s members: 60 frames
    return TL.Succession(Write(subject("b"), 2), Write(subject("c"), 3))


def _fractional_inner():  # a Succession of 0.55 s and 0.5 s: 31.5 frames
    return TL.Succession(Write(subject("b"), 2, run_time=0.55), Write(subject("c"), 3, run_time=0.5))


def _refused_then_remedied(scene) -> str:
    s, group = scene(False)
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    s, _ = scene(True)
    s.to_wire()  # the same members in a Sequential build
    return str(e.value).replace(f"{group.site[0]}:{group.site[1]}", "SITE")


@pytest.mark.parametrize("kw,fact", [
    (dict(rate_func=smooth), "the rate smooth"),
    (dict(run_time=4), "a run time of 4 s where its members total 3 s"),
    (dict(rate_func=smooth, run_time=4), "the rate smooth and a run time of 4 s where its members total 3 s"),
], ids=["rate", "run_time", "both"])
def test_a_group_in_a_succession_that_maps_its_members_time_is_refused_with_the_facts(kw, fact) -> None:
    text = _refused_then_remedied(_succession_with_group(_whole_inner, **kw))
    assert text == (f"Succession: Succession at SITE is a group with intervals of its own in a Succession whose "
                    f"rate or run time maps its members' time ({fact}), which Manim samples frame by frame: write "
                    "the Succession as a Sequential.")


def test_a_group_whose_window_in_a_succession_is_not_whole_frames_is_refused_with_the_facts() -> None:
    text = _refused_then_remedied(_succession_with_group(_fractional_inner))
    assert text == ("Succession: Succession at SITE is a group with intervals of its own whose window in the "
                    "Succession is not whole frames (31.5 frames at 30 fps), which Manim samples frame by frame: "
                    "write the Succession as a Sequential.")


def test_a_group_in_a_succession_meeting_both_causes_is_refused_with_both_facts() -> None:
    text = _refused_then_remedied(_succession_with_group(_fractional_inner, rate_func=smooth))
    assert text == ("Succession: Succession at SITE is a group with intervals of its own in a Succession whose "
                    "rate or run time maps its members' time (the rate smooth), and its window there is not whole "
                    "frames (31.5 frames at 30 fps), which Manim samples frame by frame: write the Succession as a "
                    "Sequential.")


def test_a_group_whose_window_starts_off_the_frame_grid_is_refused_with_the_facts() -> None:
    """The group's own length is whole frames (60), but the member before it, of 0.55 s,
    puts its start at frame 16.5."""
    text = _refused_then_remedied(_succession_with_group(_whole_inner, first=0.55))
    assert text == ("Succession: Succession at SITE is a group with intervals of its own whose window in the "
                    "Succession is not whole frames (60 frames from frame 16.5 at 30 fps), which Manim samples "
                    "frame by frame: write the Succession as a Sequential.")


def test_a_group_handed_control_after_its_lagged_start_is_refused_with_the_facts() -> None:
    """Under a lag_ratio of 0.5, `Succession(Write(a), Succession(Write(b)))` gives the inner
    group frames 15 to 45 by its members' times, but hands it control when the first member
    ends, at 30: whole frames, a linear rate and the default run time, and still not its own
    leaf."""
    text = _refused_then_remedied(_succession_with_group(
        lambda: TL.Succession(Write(subject("b"), 2)), lag_ratio=0.5))
    assert text == ("Succession: Succession at SITE is a group with intervals of its own whose window in the "
                    "Succession runs frames 30 to 45 where its members' times give 15 to 45, which Manim samples "
                    "frame by frame: write the Succession as a Sequential.")


# -- hand-offs on exact boundaries, and instant edits that join a member's start ---------------
def test_a_handoff_off_the_binary_grid_lands_on_its_frame(pld_ir) -> None:
    """1/10 s then 1/2 s at 30 fps: the hand-off is frame 3 of 18, where the group's
    time in floats, (3/18) · 0.6, falls just short of 0.1."""
    from fractions import Fraction

    x, y = subject("x"), subject("y")
    g = TL.LaggedStart(Write(x, 1, run_time=Fraction(1, 10)), Write(y, 3, run_time=0),
                       Write(x, 2, run_time=Fraction(1, 2)), lag_ratio=1)
    s = TL.Scene(fps=30)
    s.add(x, y)
    g.key = "g"
    s.timeline = g
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    got = [ev.prop("x", "opacity", k)[0] for k in range(19)]
    at = [ev.prop("y", "opacity", k)[0] for k in range(19)]
    assert got[2] == pytest.approx(10 + 2 / 3)
    assert got[3] == pytest.approx(20.0) and got[18] == pytest.approx(21.0)
    assert at[2] == pytest.approx(1.0) and at[3] == pytest.approx(31.0)  # the instant member finishes on frame 3


def _two_squares():
    from .test_animate import square

    a, b = square(), square(at=(3.0, 0.0))
    a.node.key, b.node.key = "a", "b"
    return a, b


_JOINS = {
    "same property, instant first": lambda a, b: (a.animate(run_time=0).shift(C.RIGHT), a.animate.shift(C.UP)),
    "same property, instant second": lambda a, b: (a.animate.shift(C.UP), a.animate(run_time=0).shift(C.RIGHT)),
    "a capture, instant first": lambda a, b: (a.animate(run_time=0).shift(C.RIGHT), b.animate.move_to(a)),
    "a capture, instant second": lambda a, b: (b.animate.move_to(a), a.animate(run_time=0).shift(C.RIGHT)),
    "a capture by another instant edit": lambda a, b: (a.animate(run_time=0).shift(C.RIGHT),
                                                       b.animate(run_time=0).move_to(a)),
}


@pytest.mark.parametrize("case", list(_JOINS))
@pytest.mark.parametrize("form", [TL.AnimationGroup, TL.Parallel])
def test_an_instant_join_applies_the_edit_before_a_capture(case, form, pld_ir):
    a, b = _two_squares()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(form(*_JOINS[case](a, b)), TL.Wait(.1))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    if "same property" in case:
        assert ev.prop("a", "translation", 15) == pytest.approx((1.0, .5, 0.0))
        assert ev.prop("a", "translation", 30) == pytest.approx((1.0, 1.0, 0.0))
    else:
        f = len(ev.frames) - 1
        assert ev.prop("a", "translation", f) == pytest.approx((1.0, 0.0, 0.0))
        assert ev.prop("b", "translation", f) == pytest.approx((-2.0, 0.0, 0.0))


def test_an_instant_after_a_move_takes_its_end_state(pld_ir):
    a, _ = _two_squares()
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.AnimationGroup(a.animate.shift(C.UP), a.animate(run_time=0).shift(C.RIGHT), lag_ratio=1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert ev.prop("a", "translation", 15) == pytest.approx((0, .5, 0))
    assert ev.prop("a", "translation", 30) == pytest.approx((1, 1, 0))


def test_instant_edits_a_group_can_order_still_build(pld_ir) -> None:
    x = subject("x")
    got = group_values(pld_ir, TL.AnimationGroup(Write(x, 1, run_time=0), Write(x, 2)), x, 30)
    assert got[0] == pytest.approx(20.0) and got[30] == pytest.approx(21.0)
    x = subject("x")
    got = group_values(pld_ir, TL.AnimationGroup(Write(x, 1), Write(x, 2, run_time=0), lag_ratio=1), x, 30)
    assert got[15] == pytest.approx(10.5) and got[30] == pytest.approx(21.0)


def test_a_members_read_costs_the_same_at_any_group_size() -> None:
    """`group_time` and `member_progress` of one member cost the same in a group of 100, 400
    or 800 members. Timed per read, best of five."""
    import time

    per = {}
    for n in (100, 400, 800):
        g = TL.AnimationGroup(*[TL.Wait(0.1) for _ in range(n)], lag_ratio=1)
        best = float("inf")
        for _ in range(5):
            t0 = time.perf_counter()
            for k in range(n):
                g.member_progress(k, g.group_time(0.5))
            best = min(best, (time.perf_counter() - t0) / n)
        per[n] = best
    assert per[800] < 3 * per[100] and per[400] < 3 * per[100], per
