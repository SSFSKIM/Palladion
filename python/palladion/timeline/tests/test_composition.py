"""Manim's groups beyond the goldens (C3 AD5): two members of a lagged group on one
property, what a member may not be anchored to, paint slots and `.until`, as the wire
says them (`wiremodel.py`; spans from `pld-ir` where the solve decides them)."""

from __future__ import annotations

import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.core import Path as CorePath
from palladion.core import Tracker
from palladion.ir import schema_fb as fb
from palladion.rate import linear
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
    return M.Mobject(Tracker(key=key))


def group_values(g, subject_handle, frames: int, prop=P.Opacity) -> list:
    s = TL.Scene(fps=30)
    s.add(subject_handle)
    g.key = "g"
    s.timeline = g
    pl = Played(s, "g")
    return [pl.model.value(pl.index(subject_handle), prop, k, pl.spans, unset=(1.0,))[0] for k in range(frames + 1)]


def test_two_members_on_one_property_show_the_last_listed_inside_its_window() -> None:
    x = subject("x")
    got = group_values(TL.LaggedStart(Write(x, 1), Write(x, 2), lag_ratio=0.5), x, 45)
    # A over [0, 30], B over [15, 45]: A alone, then B (last listed) where both are open
    assert got[0] == pytest.approx(10.0) and got[10] == pytest.approx(10 + 10 / 30)
    assert got[15] == pytest.approx(20.0) and got[30] == pytest.approx(20.5)
    assert got[45] == pytest.approx(21.0)


def test_between_windows_the_value_last_written_holds() -> None:
    x = subject("x")
    got = group_values(TL.LaggedStart(Write(x, 1), Write(x, 2), lag_ratio=1.5), x, 75)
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


def test_paint_order_is_the_order_of_first_introduction_in_the_tree() -> None:
    x, y, z, w = subject("x"), subject("y"), subject("z"), subject("w")
    s = TL.Scene(fps=30)
    s.add(x, y)
    # x introduced again keeps its slot (a named difference: Manim moves it to the top);
    # w is pinned before z in time but comes after it in the tree
    s.timeline = TL.Sequential(TL.Parallel(Show(z).at(3.0), Show(w).at(1.0)), Hide(x), Show(x))
    assert root_order(s) == ["x", "y", "z", "w"]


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


def test_a_succession_nested_in_groups_is_placed_at_its_offset() -> None:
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
    t = model.comp.Timing()
    lags = [t.Intervals(i).Preferred() for i, lab in enumerate(model.labels) if lab == "lag"]
    assert lags == [45 * 705_600_000 // 30]  # 1 s of x, then 0.5 s of the inner wait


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


def test_a_succession_too_long_for_the_engine_is_refused_before_it_is_sampled() -> None:
    import time

    s = TL.Scene(fps=30)
    s.timeline = TL.Succession(TL.Wait(1), TL.Wait(1), run_time=1e12)
    t0 = time.perf_counter()
    with pytest.raises(ValueError, match="longer than"):
        s.to_wire()
    assert time.perf_counter() - t0 < 1.0


def test_a_long_succession_finds_its_hand_offs_without_a_table_of_its_frames() -> None:
    import tracemalloc

    s = TL.Scene(fps=60)
    s.timeline = TL.Succession(TL.Wait(1, key="w0"), TL.Wait(2, key="w1"), run_time=3e6)  # 1.8e8 frames
    tracemalloc.start()
    model = Model(s.to_wire())
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    assert peak < 50e6
    t = model.comp.Timing()
    assert t.Intervals(model.labels.index("w0")).Preferred() == 60_000_000 * 705_600_000 // 60
