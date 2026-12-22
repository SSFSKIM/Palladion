"""A container's family methods on `.animate` (C3 V8, M3; Z6): one key pose per animation,
declared through `Scene.layout_pose` with the animation's interval and rate; the tree does
not change in time; order in a pose is absolute; presence follows the method. V3's
builder hands the container its calls, and at the compile the core scene the pose is
declared on (`_layout_pose(..., scene=compiler.core)`)."""

from __future__ import annotations

import inspect

import numpy as np
import pytest

from palladion import expr as X
from palladion import timeline as TL
from palladion.ir import schema_fb as fb
from palladion.layout import Flex, Grid
from palladion.layout.measure import RecordedLayout, layout_request
from palladion.mobject import using_measure_provider
from palladion.rate import ease_out_back, linear
from palladion.timeline.tests.wiremodel import Model

from .test_vocabulary import rect
from .wire import NONE, Package

P = fb.PropertyId
T = fb.TrackSizing
FLICKS = 705_600_000



class FadeOut(TL.Animation):
    """Stands for V5's FadeOut: off screen from its end, its opacity to 0 over it."""

    def removes(self):
        return list(self.mobjects)

    def changes(self):
        return [TL.Change(n, "opacity", lambda p, cur: (1.0 - self.alpha(p),), tween=(1.0, 0.0, self.rate_func))
                for n in self.subjects()]


def keyed(*keys):
    return [rect(key=k) for k in keys]


def wired(*on_screen, timeline) -> tuple[Package, Model, TL.Scene]:
    s = TL.Scene(fps=30)
    s.add(*on_screen)
    s.timeline = timeline
    w = s.to_wire()
    return Package(w), Model(w), s


def seconds(p: Package, interval: int) -> float:
    return p.lengths[interval] / FLICKS


# -- one pose per animation -------------------------------------------------------------------

def test_a_layout_method_is_one_pose_over_the_animations_interval_and_rate() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, gap=0.3, key="row")
    p, model, _ = wired(row, timeline=TL.Sequential(row.animate(key="spread").layout(gap=0.8)))
    line = inspect.currentframe().f_lineno - 1
    (pose,) = p.poses()
    assert (pose.container, p.labels[pose.interval], seconds(p, pose.interval)) == ("row", "spread", 1.0)
    assert pose.rate != NONE and pose.line == line  # smooth, .animate's default
    assert pose.sets == {"row": {"gap": 0.8}}
    assert p.container("row")["gap"] == 0.3  # the base is untouched
    for key in ("row", "a", "b"):  # re-layout is never a tween
        assert not any(n == model.node(key) for n, _ in model.tracks)


def test_chained_methods_are_one_pose_and_the_instant_form_steps() -> None:
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate(run_time=2, rate_func=linear).remove(b).layout(gap=0.2),
                                                row.animate(run_time=0).layout(gap=0.3)))
    first, step = p.poses()
    assert first.sets == {"row": {"gap": 0.2}, "b": {"in_flow": False}}
    assert (seconds(p, first.interval), first.rate) == (2.0, NONE)  # linear is the sentinel
    assert (seconds(p, step.interval), step.rate, step.sets) == (0.0, NONE, {"row": {"gap": 0.3}})


def test_a_rate_function_is_traced_as_a_tweens() -> None:
    row = Flex(*keyed("a"), key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate(rate_func=ease_out_back).layout(width=3.0)))
    (pose,) = p.poses()
    assert pose.rate != NONE and pose.rate < p.comp.Expr().NodesLength()


def test_a_pose_may_make_a_member_absent_or_follow_time() -> None:
    a = rect(key="a")
    row = Flex(a, width=6.0, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.layout(width=None, gap=0.1 * X.time()),
                                                row.animate.layout(a, basis=None, grow=1)))
    assert [q.sets for q in p.poses()] == [{"row": {"gap": "expr", "width": None}},
                                           {"a": {"grow": 1.0, "basis": None}}]


def test_a_grid_pose_names_tracks_or_a_count() -> None:
    cell = rect(key="cell")
    card = Grid(cell, columns=("auto", "1fr"), key="card")
    p, _, _ = wired(card, timeline=TL.Sequential(card.animate.layout(columns=3, justify="end"),
                                                 card.animate.layout(rows=("2fr", 1.5), areas=["c c c", ". . ."]),
                                                 card.animate.layout(cell, area="c", align="center")))
    tracks, rows, item = (q.sets for q in p.poses())
    assert tracks == {"card": {"columns": 3, "column_tracks": None, "justify_items": fb.FlexAlign.End}}
    assert rows == {"card": {"rows": 2, "row_tracks": ((T.Fraction, 2.0), (T.Fixed, 1.5)), "areas": ("c c c", ". . .")}}
    assert item == {"cell": {"area": "c", "align_self": fb.ItemAlign.Center}}


def test_a_chain_of_a_layout_method_and_a_property_change_is_one_animation() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    anim = row.animate(key="both").remove(b).set_opacity(0.6)
    p, model, _ = wired(row, timeline=TL.Sequential(anim))
    (pose,) = p.poses()
    assert pose.sets == {"b": {"in_flow": False}} and p.labels[pose.interval] == "both"
    # Manim's target copy no longer holds b after the remove: the opacity is a's alone
    # (its stroke's: a rectangle with no fill gets none)
    assert model.clips(model.node("a"), P.StrokeOpacity) and not model.clips(model.node("b"), P.StrokeOpacity)
    assert not model.clips(model.node("a"), P.FillOpacity)


# -- the tree does not change in time; presence follows the method -------------------------------

def test_add_makes_an_item_for_the_whole_scene_out_of_the_flow_until_its_pose() -> None:
    a, x = keyed("a", "x")
    row = Flex(a, key="row")
    anim = row.animate.add(x)
    assert anim.introduces_at_end() == [(x, None)] and anim.removes() == []
    p, model, _ = wired(row, timeline=TL.Sequential(TL.Wait(1), anim))
    assert p.children("row") == ["a", "x"] and row.submobjects == [a, x]
    assert p.item("x") == {"in_flow": False}  # on the base: no slot until the pose
    (pose,) = p.poses()
    assert pose.sets == {"a": {"order": 0}, "x": {"in_flow": True, "order": 1}}  # joining states every order
    i = model.node("x")
    assert model.base[(i, P.Visible)] == (0.0,)
    (step,) = model.clips(i, P.Visible)  # on at the pose's end, not before
    assert step.end == (1.0,)


def test_remove_takes_an_item_out_of_the_flow_at_its_pose_and_leaves_it_a_child() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    anim = row.animate.remove(b)
    assert anim.removes() == [b] and anim.introduces_at_end() == []
    p, model, _ = wired(row, timeline=TL.Sequential(anim))
    assert p.children("row") == ["a", "b"] and p.item("b") is None
    assert p.poses()[0].sets == {"b": {"in_flow": False}}
    assert [c.end for c in model.clips(model.node("b"), P.Visible)] == [(0.0,)]


def test_in_flow_changes_the_flow_without_presence() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    out = row.animate.layout(b, in_flow=False)
    back = row.animate.layout(b, in_flow=True)
    assert out.removes() == [] and out.introduces_at_end() == [] and back.introduces_at_end() == []
    p, model, _ = wired(row, timeline=TL.Sequential(out, back))
    assert [q.sets for q in p.poses()] == [{"b": {"in_flow": False}},
                                           {"b": {"in_flow": True, "order": 1}, "a": {"order": 0}}]
    assert model.clips(model.node("b"), P.Visible) == []


# -- order in a pose is absolute -------------------------------------------------------------------

@pytest.mark.parametrize("method, expected", [
    (lambda row, a, b, c, d: row.animate.insert(1, d), ["a", "d", "b", "c"]),
    (lambda row, a, b, c, d: row.animate.add_to_back(d), ["d", "a", "b", "c"]),
    (lambda row, a, b, c, d: row.animate.reorder(c, a, b), ["c", "a", "b"]),
    (lambda row, a, b, c, d: row.animate.invert(), ["c", "b", "a"]),
    (lambda row, a, b, c, d: row.animate.sort(submob_func=lambda m: {"a": 3, "b": 1, "c": 2}[m.node.key]),
     ["b", "c", "a"]),
    (lambda row, a, b, c, d: row.animate.reorder(a, b, c), ["a", "b", "c"]),  # the same order, still stated
])
def test_a_pose_that_orders_sets_order_on_every_item_then_in_the_flow(method, expected) -> None:
    a, b, c, d = keyed("a", "b", "c", "d")
    row = Flex(a, b, c, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(method(row, a, b, c, d)))
    (pose,) = p.poses()
    assert {k: m["order"] for k, m in pose.sets.items()} == {k: i for i, k in enumerate(expected)}
    if "d" in expected:
        assert pose.sets["d"]["in_flow"] is True and p.item("d") == {"in_flow": False}


def test_shuffle_takes_a_seed_on_animate_too() -> None:
    import random

    items = keyed(*"abcdef")
    row = Flex(*items, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.shuffle(), row.animate.shuffle(seed=3)))
    first, second = ([k for k, _ in sorted(q.sets.items(), key=lambda kv: kv[1]["order"])] for q in p.poses())
    expected = list("abcdef")
    random.Random(0).shuffle(expected)
    assert first == expected
    random.Random(3).shuffle(expected)
    assert second == expected


def test_the_flow_is_tracked_through_the_poses_in_the_order_written() -> None:
    """After a reorder, an add appends to the order written then, not to node order: so the
    pose states every item's order, and a later remove states none."""
    a, b, c, d = keyed("a", "b", "c", "d")
    row = Flex(a, b, c, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.reorder(c, b, a), row.animate.add(d),
                                                row.animate.remove(b), row.animate.add(b)))
    reorder, add_d, remove_b, add_b = (q.sets for q in p.poses())
    assert [p.flow("row", k) for k in (1, 2, 3, 4)] == [list("cba"), list("cbad"), list("cad"), list("cadb")]
    assert add_d == {"c": {"order": 0}, "b": {"order": 1}, "a": {"order": 2}, "d": {"in_flow": True, "order": 3}}
    assert remove_b == {"b": {"in_flow": False}}
    assert add_b == {"c": {"order": 0}, "a": {"order": 1}, "d": {"order": 2}, "b": {"in_flow": True, "order": 3}}


def test_sort_on_animate_reads_the_base_layout_once() -> None:
    a, b = rect(2, 1, "a"), rect(1, 1, "b")
    row = Flex(a, b, gap=0.5, key="row")
    provider = RecordedLayout({layout_request(row): [(-1.75, -0.5, 1.75, 0.5, 0, 0, -0.5),
                                                     (-1.75, -0.5, 0.25, 0.5, -0.75, 0, -0.5),
                                                     (0.75, -0.5, 1.75, 0.5, 1.25, 0, -0.5)]})
    with using_measure_provider(provider):
        p, _, _ = wired(row, timeline=TL.Sequential(row.animate.sort(point_to_num_func=lambda c: -c[0])))
    assert p.poses()[0].sets == {"b": {"order": 0}, "a": {"order": 1}} and p.flow("row") == ["b", "a"]
    assert len(provider.asked) == 1


def test_a_second_build_of_the_scene_tracks_the_flow_afresh() -> None:
    """The poses of an earlier build are not the flow's history in the next one."""
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.remove(a), row.animate.add(a))
    first = [q.sets for q in Package(s.to_wire()).poses()]
    assert first == [{"a": {"in_flow": False}}, {"b": {"order": 0}, "a": {"in_flow": True, "order": 1}}]
    assert [q.sets for q in Package(s.to_wire()).poses()] == first


def test_an_add_whose_item_is_not_last_in_node_order_states_the_order() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    row.layout(a, in_flow=False)
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.add(a)))
    assert p.poses()[0].sets == {"b": {"order": 0}, "a": {"in_flow": True, "order": 1}}


def test_poses_are_declared_in_the_order_written_and_a_parallels_in_tree_order() -> None:
    a, b = keyed("a", "b")
    left, right = Flex(a, key="left"), Flex(b, key="right")
    p, _, _ = wired(left, right, timeline=TL.Parallel(left.animate(run_time=2).layout(gap=1.0),
                                                      right.animate(run_time=1).layout(gap=2.0)))
    assert [q.container for q in p.poses()] == ["left", "right"]  # the build applies them by their ends


# -- reads stay the base's ---------------------------------------------------------------------------

def test_a_python_read_after_a_pose_is_the_base_state() -> None:
    a, b = rect(2, 1, "a"), rect(1, 1, "b")
    row = Flex(a, b, gap=0.5, key="row")
    provider = RecordedLayout({layout_request(row): [(-1.75, -0.5, 1.75, 0.5, 0, 0, -0.5),
                                                     (-1.75, -0.5, 0.25, 0.5, -0.75, 0, -0.5),
                                                     (0.75, -0.5, 1.75, 0.5, 1.25, 0, -0.5)]})
    with using_measure_provider(provider):
        s = TL.Scene(fps=30)
        s.add(row)
        s.timeline = TL.Sequential(row.animate.reorder(b, a), row.animate.layout(gap=2.0))
        before = row[1].get_center()
        s.to_wire()
        assert np.allclose(row[1].get_center(), before) and np.allclose(before, (1.25, 0, 0))
        assert len(provider.asked) == 1


# -- what a pose refuses --------------------------------------------------------------------------------

def test_a_reorder_that_is_not_the_flow_at_its_pose_is_refused_naming_its_line() -> None:
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.remove(c),
                               row.animate.reorder(c, b, a))
    line = inspect.currentframe().f_lineno - 1
    with pytest.raises(ValueError, match=rf"row\.animate\.reorder\(\.\.\.\) \(at .*:{line}\): .*'c'.* is out of the "
                                         r"flow of Flex 'row'.*'a', .*'b'"):
        s.to_wire()


def test_an_item_that_is_not_the_containers_is_refused_naming_the_form() -> None:
    a, stray = keyed("a", "stray")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row, stray)
    s.timeline = TL.Sequential(row.animate.layout(stray, grow=1))
    with pytest.raises(ValueError, match=r"'stray' is not an item of Flex 'row' at this pose.*row\.animate\.add"):
        s.to_wire()
    s.timeline = TL.Sequential(row.animate.remove(stray))
    with pytest.raises(ValueError, match="not an item of Flex 'row'"):
        s.to_wire()


@pytest.mark.parametrize("make, error, message", [
    (lambda row, a: row.animate.invert(recursive=True), ValueError, "a pose is one container's"),
    (lambda row, a: row.animate.shuffle(True), ValueError, "a pose is one container's"),
    (lambda row, a: row.animate.shuffle(seed="x"), TypeError, "a seed is a whole number"),
    (lambda row, a: row.animate.insert(a), TypeError, r"insert\(\) missing 1 required positional argument"),
    (lambda row, a: row.animate.add(3), TypeError, "is a int: an item of a pose is a handle"),
    (lambda row, a: row.animate.layout(3, grow=1), TypeError, "is a int: an item of a pose is a handle"),
    (lambda row, a: row.animate.layout(None, width=3), TypeError, "None is no item"),
    (lambda row, a: row.animate.insert("1", a), TypeError, "an index is a whole number"),
])
def test_a_call_a_pose_cannot_take_is_refused_where_it_is_written(make, error, message) -> None:
    """V3's builder asks the container for a call's presence as the call is written, and
    that binds its arguments."""
    a = rect(key="a")
    row = Flex(a, key="row")
    with pytest.raises(error, match=message):
        make(row, a)
    assert row.submobjects == [a] and a.node.layout_item is None and row.node.width is None


@pytest.mark.parametrize("make, error, message", [
    (lambda row, a: row.animate.layout(colour=1), ValueError, r"row\.animate\.layout\(\.\.\.\) takes direction"),
    (lambda row, a: row.animate.layout(a, order=1), ValueError, r"not a member.*row\.reorder"),
])
def test_a_value_a_pose_cannot_take_is_refused_at_the_hand_over(make, error, message) -> None:
    a = rect(key="a")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(make(row, a))
    with pytest.raises(error, match=message):
        s.to_wire()
    assert row.submobjects == [a] and a.node.layout_item is None


# -- fix round 1: one working model of the flow --------------------------------------------------------

def test_a_pose_that_joins_an_item_states_every_order_so_the_order_of_application_cannot_lose_it() -> None:
    """A long `add` beside a short `reorder` in a Parallel: the build applies the short one
    first, and the long one's pose still leaves the flow it was written against."""
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(
        row.animate.reorder(c, a, b), row.animate.remove(b),
        TL.Parallel(row.animate(run_time=2).add(b), row.animate(run_time=1).reorder(a, b, c))))
    assert p.poses()[2].sets == {"c": {"order": 0}, "a": {"order": 1}, "b": {"in_flow": True, "order": 2}}
    assert p.flow("row", applied=[0, 1, 3, 2]) == ["c", "a", "b"]  # by their ends: the short reorder first


@pytest.mark.parametrize("chain, expected", [
    (lambda row, a, b, c: row.animate.invert().layout(b, in_flow=False).layout(b, in_flow=True), ["c", "b", "a"]),
    (lambda row, a, b, c: row.animate.add_to_back(b, c, b), ["b", "c", "a"]),
    (lambda row, a, b, c: row.animate.add(b, a, b), ["c", "a", "b"]),
    (lambda row, a, b, c: row.animate.add_to_back(c).insert(1, b), ["c", "b", "a"]),
])
def test_each_method_of_a_chain_sees_what_the_earlier_ones_did(chain, expected) -> None:
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(chain(row, a, b, c)))
    assert p.flow("row") == expected


@pytest.mark.parametrize("chain", [
    lambda row, a, b, c: row.add_to_back(b, c, b),
    lambda row, a, b, c: row.add(b, a, b),
    lambda row, a, b, c: row.invert(),
])
def test_a_base_edit_and_its_pose_give_one_flow(chain) -> None:
    def flow(posed: bool) -> list[str]:
        a, b, c = keyed("a", "b", "c")
        row = Flex(a, b, c, key="row")
        if not posed:
            chain(row, a, b, c)
            s = TL.Scene(fps=30)
            s.add(row)
            return Package(s.to_wire()).flow("row")
        return wired(row, timeline=TL.Sequential(chain(row.animate, a, b, c)))[0].flow("row")

    assert flow(False) == flow(True)


def test_an_insert_counts_the_items_in_the_flow_on_the_base_and_in_a_pose() -> None:
    def flow(posed: bool) -> list[str]:
        a, b, c, d = keyed("a", "b", "c", "d")
        row = Flex(a, b, c, key="row")
        row.layout(b, in_flow=False)
        if posed:
            return wired(row, timeline=TL.Sequential(row.animate.insert(1, d)))[0].flow("row")
        row.insert(1, d)
        s = TL.Scene(fps=30)
        s.add(row)
        return Package(s.to_wire()).flow("row")

    assert flow(False) == flow(True) == ["a", "d", "c"]


def test_a_base_sort_sorts_the_flow_and_reads_no_item_out_of_it() -> None:
    a, b, c = rect(2, 1, "a"), rect(1, 1, "b"), rect(1, 1, "c")
    row = Flex(a, b, c, gap=0.5, key="row")
    row.layout(b, in_flow=False)
    provider = RecordedLayout({layout_request(row): [(-1.75, -0.5, 1.75, 0.5, 0, 0, -0.5),
                                                     (-1.75, -0.5, 0.25, 0.5, -0.75, 0, -0.5),
                                                     (0.75, -0.5, 1.75, 0.5, 1.25, 0, -0.5)]})
    with using_measure_provider(provider):
        row.sort(point_to_num_func=lambda p: -p[0])
    assert row.submobjects == [c, b, a]


def test_a_posed_sort_of_an_item_with_no_base_slot_names_submob_func() -> None:
    a, x = keyed("a", "x")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x), row.animate.sort())
    with using_measure_provider(RecordedLayout()), pytest.raises(ValueError, match=r"no slot on the base.*"
                                                                                  r"sort\(submob_func=\.\.\.\)"):
        s.to_wire()


def test_a_chain_that_takes_an_item_out_and_puts_it_back_has_the_net_effect() -> None:
    """V3: in a layout chain each handle's last membership call wins, and the flow is the
    chain's net effect, as Manim's target copy has it: out, then back at the end."""
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    anim = row.animate.remove(a).add(a)
    assert anim.removes() == [] and anim.introduces_at_end() == [(a, None)]
    p, model, _ = wired(row, timeline=TL.Sequential(anim))
    assert row.submobjects == [a, b, c] and p.item("a") is None
    (pose,) = p.poses()
    assert pose.sets == {"a": {"in_flow": True, "order": 2}, "b": {"order": 0}, "c": {"order": 1}}
    assert p.flow("row") == ["b", "c", "a"]
    assert all(c.end != (0.0,) for c in model.clips(model.node("a"), P.Visible))  # on screen throughout


def test_a_chain_that_puts_an_item_in_and_takes_it_out_has_the_net_effect() -> None:
    """The last call is a leave: the item is out of the flow at the pose's end and off
    screen from it; a new item is still adopted (Manim's target copy held it in between),
    and never on screen."""
    a, b, x = keyed("a", "b", "x")
    row = Flex(a, b, key="row")
    anim = row.animate.add(x).remove(x)
    assert anim.removes() == [x] and anim.introduces_at_end() == []
    p, model, _ = wired(row, timeline=TL.Sequential(TL.Wait(1), anim))
    assert row.submobjects == [a, b, x] and p.item("x") == {"in_flow": False}
    (pose,) = p.poses()
    assert pose.sets == {"a": {"order": 0}, "b": {"order": 1}, "x": {"in_flow": False, "order": 2}}
    assert p.flow("row") == ["a", "b"]
    i = model.node("x")
    assert model.base[(i, P.Visible)] == (0.0,) and all(c.end == (0.0,) for c in model.clips(i, P.Visible))
    row = Flex(*keyed("a", "b"), key="row")  # an item already in the flow: out at the pose's end
    a, b = row.submobjects
    anim = row.animate.add(b).remove(b)
    assert anim.removes() == [b] and anim.introduces_at_end() == []
    p, model, _ = wired(row, timeline=TL.Sequential(anim))
    assert p.poses()[0].sets == {"a": {"order": 0}, "b": {"in_flow": False, "order": 1}}
    assert p.flow("row") == ["a"]
    assert [c.end for c in model.clips(model.node("b"), P.Visible)][-1:] == [(0.0,)]


@pytest.mark.parametrize("chain, message", [
    (lambda row, a, x: row.animate.add(x).reorder(a), r"reorder.*'x'"),
    (lambda row, a, x: row.animate.add(x).layout(gap=(1, 2)), "1 component"),
    (lambda row, a, x: row.animate.add(x).layout(x, grow=-1), "finite and >= 0"),
    (lambda row, a, x: row.animate.layout(gap=(1, 2)).layout(gap=1), "1 component"),
])
def test_a_refused_chain_changes_nothing(chain, message) -> None:
    a, x = keyed("a", "x")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(chain(row, a, x))
    with pytest.raises((ValueError, TypeError), match=message):
        s.to_wire()
    assert row.submobjects == [a] and x.node.layout_item is None and x.node.parent is None


def test_a_failed_compile_leaves_no_trace_of_the_adoption() -> None:
    """V3's builder undoes a hand-over whose compile failed: the item is not the
    container's, and its node carries nothing the adoption wrote, so it lays out as before
    in another container; the next build adopts it again."""
    a, x = keyed("a", "x")
    x.node.set_layout_item(grow=1.0)
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x), row.animate.reorder(a))  # the flow is a, x by then
    with pytest.raises(ValueError, match="names 1 item"):
        s.to_wire()
    assert row.submobjects == [a] and x.node.parent is None and x.node.layout_item == {"grow": 1.0}
    s.timeline = TL.Sequential(row.animate.add(x))
    p = Package(s.to_wire())
    assert p.children("row") == ["a", "x"] and p.item("x") == {"in_flow": False, "grow": 1.0}


def test_an_undone_adoption_restores_an_item_out_of_the_flow_as_it_was() -> None:
    """The settings are taken before anything of the adoption touches the item: `add`
    puts an item back in the flow, and the undo must not keep that."""
    a, x = keyed("a", "x")
    row = Flex(a, x, key="row")
    row.layout(x, in_flow=False, grow=1.0, align="center")
    row.remove(x)  # detached, still stating what it stated as an item
    was = dict(x.node.layout_item)
    assert was["in_flow"] is False
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x), row.animate.reorder(a))
    with pytest.raises(ValueError, match="names 1 item"):
        s.to_wire()
    assert row.submobjects == [a] and x.node.parent is None and x.node.layout_item == was
    y = rect(key="y")  # two adoptions into the container in one hand-over, undone in turn
    s.timeline = TL.Sequential(row.animate.add(x), row.animate.add(y), row.animate.reorder(a))
    with pytest.raises(ValueError, match="names 1 item"):
        s.to_wire()
    assert row.submobjects == [a] and (x.node.layout_item, y.node.layout_item) == (was, None)


def test_an_adoptions_undo_ends_with_its_build() -> None:
    """After a build that succeeded, nothing restores the settings an item had before its
    adoption: the author's base `remove` is refused (the timeline took the container), and
    a detach on V3's settling path restores nothing either (the undo is V3's to run, only
    for a compile that failed)."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject.handle import settling

    a, x = keyed("a", "x")
    x.node.set_layout_item(grow=1.0)
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x))
    s.to_wire()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        row.remove(x)
    assert x.node.layout_item == {"grow": 1.0, "in_flow": False}
    with settling():
        row.remove(x)
    assert x.node.layout_item == {"grow": 1.0, "in_flow": False}


@pytest.mark.parametrize("inner_pose", [
    lambda row, a: row.animate.layout(gap=1.0), lambda row, a: row.animate.reorder(a),
], ids=["an inner chain that is fine", "an inner chain that is refused"])
def test_a_compile_nested_in_the_outer_one_leaves_the_outer_adoptions_undo_alone(inner_pose) -> None:
    """A sort key compiles a second scene sharing the container while the outer compile
    runs, after the outer hand-over adopted `x`; the outer compile is then refused, and
    `x` is as it was before the outer adoption."""
    a, b, x = keyed("a", "b", "x")
    x.node.set_layout_item(grow=1.0)
    row = Flex(a, b, key="row")
    inner = TL.Scene(fps=30)
    inner.timeline = TL.Sequential(inner_pose(row, a))
    ran = []

    def key(m):
        with pytest.raises(ValueError):  # its hand-over runs, then its compile stops
            inner.to_wire()
        ran.append(m)
        return m.node.key

    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x), row.animate.sort(submob_func=key), row.animate.reorder(a))
    with pytest.raises(ValueError, match=r"reorder\(\.\.\.\) \(at .*\) names 1 item"):
        s.to_wire()
    assert ran and row.submobjects == [a, b] and x.node.parent is None and x.node.layout_item == {"grow": 1.0}


def test_an_adoption_that_fails_part_way_leaves_every_item_as_it_was(monkeypatch) -> None:
    """The adoption writes on the items only once it cannot be refused, and undoes its own
    writes if a write fails, since V3 then restores the members only."""
    a, x, y = keyed("a", "x", "y")
    x.node.set_layout_item(grow=1.0)
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x).add(y).layout(y, grow=-1))  # refused after x and y validate
    with pytest.raises(ValueError, match="finite and >= 0"):
        s.to_wire()
    assert row.submobjects == [a] and (x.node.layout_item, y.node.layout_item) == ({"grow": 1.0}, None)

    def refuse(**members):
        raise RuntimeError("the node refuses")

    monkeypatch.setattr(y.node, "set_layout_item", refuse)  # a write that fails after x's
    s.timeline = TL.Sequential(row.animate.add(x, y))
    with pytest.raises(RuntimeError, match="the node refuses"):
        s.to_wire()
    assert row.submobjects == [a] and (x.node.layout_item, y.node.layout_item) == ({"grow": 1.0}, None)


def test_an_explicit_none_is_no_item() -> None:
    a = rect(key="a")
    row = Flex(a, key="row")
    with pytest.raises(TypeError, match="None is no item"):
        row.layout(None, width=3)
    with pytest.raises(TypeError, match="None is no item"):
        row.animate.layout(None, width=3)
    assert row.node.width is None


def test_a_compile_nested_in_another_keeps_the_outer_ones_history() -> None:
    """A sort key that builds a second scene sharing the container: the outer build's
    record of its poses is its own."""
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    inner = TL.Scene(fps=30)
    inner.timeline = TL.Sequential(row.animate.layout(gap=1.0))
    rank = {"a": 0, "b": 1, "c": 2}

    def key(m):
        with pytest.raises(ValueError, match="which is on another scene"):  # its pose is declared, then refused
            inner.to_wire()
        return rank[m.node.key]

    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.remove(a), row.animate.sort(submob_func=key),
                                                row.animate.reorder(c, b)))  # a is out of the flow by then
    assert [q.sets for q in p.poses()][1:] == [{"a": {"order": 0}, "b": {"order": 1}, "c": {"order": 2}},
                                              {"a": {"order": 0}, "c": {"order": 1}, "b": {"order": 2}}]


# -- the wire, read raw --------------------------------------------------------------------------------

def test_a_sets_fields_are_the_schemas_ids_ascending_and_its_state_holds_only_them() -> None:
    """Field ids as package.fbs writes them (FlexContainer gap 5, width 9; GridContainer
    columns 0, column_tracks 12, justify_items 16; LayoutItem in_flow 0, order 1): read
    from the package, not through the emitter's own map."""
    x = rect(key="x")
    row = Flex(rect(key="a"), key="row")
    grid = Grid(rect(key="c"), columns=1, key="grid")
    p, _, _ = wired(row, grid, timeline=TL.Sequential(
        row.animate.layout(width=3.0, gap=0.8), grid.animate.layout(justify="end", columns=("auto", "1fr")),
        row.animate.add(x)))
    assert p.raw_sets(0) == [("row", [5, 9], [4, 5, 8, 9])]  # each Value's type slot beside its value
    assert p.raw_sets(1) == [("grid", [0, 12, 16], [0, 12, 16])]
    items = {key: (fields, slots) for key, fields, slots in p.raw_sets(2)}
    assert {key: fields for key, (fields, _) in items.items()} == {"a": [1], "x": [0, 1]}
    assert set(items["a"][1]) <= {1} and set(items["x"][1]) <= {0, 1} and 1 in items["x"][1]  # 0 is the default


def test_a_poses_rate_is_the_rate_function_traced() -> None:
    from palladion.rate import ease_out_back, smooth

    row = Flex(*keyed("a"), key="row")
    w = wired(row, timeline=TL.Sequential(row.animate(rate_func=smooth).layout(gap=1.0),
                                          row.animate(rate_func=ease_out_back).layout(gap=2.0)))[2].to_wire()
    model = Model(w)
    one, two = Package(w).poses()
    for pose, fn in ((one, smooth), (two, ease_out_back)):
        for t in (0.1, 0.35, 0.8):
            assert model.eval(pose.rate, params=(t,)) == pytest.approx(float(fn(t)), abs=1e-6)
    assert model.eval(one.rate, params=(0.8,)) != pytest.approx(model.eval(two.rate, params=(0.8,)), abs=1e-3)


def test_tracks_given_as_an_iterator_are_refused_at_the_hand_over() -> None:
    grid = Grid(rect(key="c"), columns=1, key="grid")
    s = TL.Scene(fps=30)
    s.add(grid)
    s.timeline = TL.Sequential(grid.animate.layout(columns=iter(["auto", "1fr"])))
    with pytest.raises(TypeError, match="a list or tuple"):
        s.to_wire()


# -- fix round 2 ----------------------------------------------------------------------------------------

def test_an_item_out_of_the_flow_keeps_its_place_across_poses_as_in_one_chain() -> None:
    """A pose that orders states every item's rank in the whole sequence, out of the flow
    too, so an item that returns at a later pose returns to its place."""
    def flow(chained: bool) -> list[str]:
        a, b, c = keyed("a", "b", "c")
        row = Flex(a, b, c, key="row")
        if chained:
            timeline = TL.Sequential(row.animate.layout(b, in_flow=False).reorder(c, a).layout(b, in_flow=True))
        else:
            timeline = TL.Sequential(row.animate.layout(b, in_flow=False), row.animate.reorder(c, a),
                                     row.animate.layout(b, in_flow=True))
        p = wired(row, timeline=timeline)[0]
        if not chained:
            assert p.poses()[1].sets == {"c": {"order": 0}, "b": {"order": 1}, "a": {"order": 2}}
        return p.flow("row")

    assert flow(True) == flow(False) == ["c", "b", "a"]


def test_a_joining_call_with_no_items_assigns_nothing() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    p, _, _ = wired(row, timeline=TL.Parallel(row.animate(run_time=2).add().layout(gap=0.5),
                                              row.animate(run_time=1).reorder(b, a)))
    assert p.poses()[0].sets == {"row": {"gap": 0.5}}
    assert p.flow("row", applied=[1, 0]) == ["b", "a"]  # by their ends: the add's pose leaves the order


@pytest.mark.parametrize("edit", [
    lambda row, d: row.insert(1, d), lambda row, d: row.reorder(*row.submobjects[::-1]),
    lambda row, d: row.sort(submob_func=lambda m: 0), lambda row, d: row.invert(), lambda row, d: row.shuffle(),
])
def test_an_index_or_an_order_is_refused_while_a_member_has_no_node_of_its_own(edit) -> None:
    from palladion.mobject import VGroup

    a, b, c, d = keyed("a", "b", "c", "d")
    group = VGroup(a, b)
    row = Flex(group, c, key="row")
    with pytest.raises(ValueError, match=r"VGroup.*no node of its own.*directly.*nested Flex or Grid"):
        edit(row, d)
    assert row.submobjects == [group, c]
    row.add(d).add_to_back(d).remove(d)  # these take no index and restate no order
    row.layout(c, grow=1)


@pytest.mark.parametrize("make", [
    lambda row, d: row.animate.insert(1, d), lambda row, d: row.animate.invert(),
    lambda row, d: row.animate.add(d).shuffle(),
])
def test_a_posed_index_or_order_is_refused_while_a_member_has_no_node_of_its_own(make) -> None:
    from palladion.mobject import VGroup

    a, b, c, d = keyed("a", "b", "c", "d")
    row = Flex(VGroup(a, b), c, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(make(row, d))
    with pytest.raises(ValueError, match="no node of its own"):
        s.to_wire()
    assert d.node.parent is None and d.node.layout_item is None


def test_a_chains_arguments_are_read_once_at_the_hand_over() -> None:
    """A list changed after the hand-over (here by an earlier pose's sort key, at the
    compile, and by the author between two builds) changes nothing the pose writes."""
    tracks = ["auto", "1fr"]
    row = Flex(*keyed("a", "b"), key="row")
    grid = Grid(rect(key="cell"), columns=1, key="grid")

    def key(m):
        tracks.append("bogus")
        return m.node.key

    s = TL.Scene(fps=30)
    s.add(row, grid)
    s.timeline = TL.Sequential(row.animate.sort(submob_func=key), grid.animate.layout(columns=tracks))
    first = Package(s.to_wire()).poses()[1].sets
    assert first == {"grid": {"columns": 2, "column_tracks": ((T.Auto, 0.0), (T.Fraction, 1.0))}}
    tracks[:] = ["min"]
    assert Package(s.to_wire()).poses()[1].sets == first


def test_an_index_is_anything_python_takes_as_one() -> None:
    a, b, c, d, e = keyed("a", "b", "c", "d", "e")
    row = Flex(a, b, key="row")
    row.insert(np.int64(1), c)
    assert row.submobjects == [a, c, b]
    with pytest.raises(TypeError, match="an index is a whole number"):
        row.insert(True, d)
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.insert(np.int64(0), d)))
    assert p.flow("row") == ["d", "a", "c", "b"]


# -- fix round 3 ----------------------------------------------------------------------------------------

@pytest.mark.parametrize("method", ["add", "add_to_back"])
def test_an_animated_add_of_an_item_already_a_child_adopts_nothing(method) -> None:
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    row.layout(a, in_flow=False)
    p, _, _ = wired(row, timeline=TL.Sequential(getattr(row.animate, method)(a)))
    assert row.submobjects == [a, b, c] and a.node.layout_item == {"in_flow": False}
    assert p.flow("row", 0) == ["b", "c"]  # the base flow is untouched
    assert p.poses()[0].sets["a"]["in_flow"] is True


@pytest.mark.parametrize("chain", [
    lambda row, a: row.add(a), lambda row, a: row.add_to_back(a), lambda row, a: row.remove(a),
    lambda row, a: row.add(a).remove(a),
], ids=["add", "add_to_back", "remove", "add then remove"])
def test_a_membership_call_naming_an_item_held_through_a_member_with_no_node_is_refused(chain) -> None:
    """`Flex(VGroup(a, b), c)`: `a` is an item through the group, so naming it in a call
    that adds or removes members is not one edit of the members (Manim's would add it a
    second time, or remove nothing). Refused on the base and on `.animate` alike, naming
    the forms that work; nothing changes."""
    from palladion.mobject import VGroup

    message = r"VMobject 'a' is an item of Flex 'row' through VGroup.*directly.*nested Flex or Grid"
    a, b, c = keyed("a", "b", "c")
    group = VGroup(a, b)
    row = Flex(group, c, key="row")
    with pytest.raises(ValueError, match=message):
        chain(row, a)
    assert row.submobjects == [group, c]
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(chain(row.animate, a))
    with pytest.raises(ValueError, match=message):
        s.to_wire()
    assert row.submobjects == [group, c] and a.node.layout_item is None
    s.timeline = TL.Sequential(row.animate.layout(a, grow=1.0))  # naming it as an item is one edit
    assert Package(s.to_wire()).poses()[0].sets == {"a": {"grow": 1.0}}


def test_an_item_of_a_container_nested_in_a_group_is_no_item_held_through_it() -> None:
    """The refusal walks through collections with no node of their own only: in
    `Flex(Group(Flex(x)))` the inner container owns `x`, so naming `x` on the outer one is
    naming a non-member (the kernel's base `remove` does nothing; a pose names no item)."""
    from palladion.mobject import Group

    x = rect(key="x")
    inner = Flex(x, key="inner")
    group = Group(inner)
    outer = Flex(group, key="outer")
    outer.remove(x)
    assert outer.submobjects == [group] and inner.submobjects == [x]
    s = TL.Scene(fps=30)
    s.add(outer)
    s.timeline = TL.Sequential(outer.animate.remove(x))
    with pytest.raises(ValueError, match=r"VMobject 'x' is not an item of Flex 'outer' at this pose"):
        s.to_wire()


def _nested():
    x = rect(key="x")
    x.node.set_layout_item(grow=1.0)
    inner = Flex(x, rect(key="y"), key="inner")
    return x, inner, Flex(inner, rect(key="a"), key="outer")


def test_a_join_of_an_item_a_nested_container_owns_is_refused_and_leaves_it_there() -> None:
    """`outer.add(x)` where `x` is an item of `inner`, inside `outer`: the tree keeps `x`
    under `inner`, so the join would not make it an item of `outer`. Refused before
    anything is written, on the base and on `.animate`, naming where it is."""
    message = r"VMobject 'x' is an item of Flex 'inner', inside Flex 'outer'.*inner\.remove\(\.\.\.\).*inner\.animate"
    x, inner, outer = _nested()
    with pytest.raises(ValueError, match=message):
        outer.add(x)
    assert outer.submobjects[0] is inner and len(outer.submobjects) == 2 and x.node.layout_item == {"grow": 1.0}
    x, inner, outer = _nested()
    s = TL.Scene(fps=30)
    s.add(outer)
    s.timeline = TL.Sequential(outer.animate.add(x))
    with pytest.raises(ValueError, match=message):
        s.to_wire()
    assert len(outer.submobjects) == 2 and x.node.parent is inner.node and x.node.layout_item == {"grow": 1.0}
    s.timeline = TL.Sequential(outer.animate.layout(gap=0.5))
    assert Package(s.to_wire()).flow("inner") == ["x", "y"]  # in its owner's flow, as it was


def test_an_undone_adoption_restores_an_item_that_never_left_its_owner(monkeypatch) -> None:
    """The undo tells the parent an item had from one it was attached to since: an item
    the adoption wrote on that stayed under its original owner is restored too."""
    from palladion.layout import relayout

    monkeypatch.setattr(relayout, "check_held", lambda *a: None)  # to reach the undo with such an item
    x, inner, outer = _nested()
    s = TL.Scene(fps=30)
    s.add(outer)
    s.timeline = TL.Sequential(outer.animate.add(x))
    with pytest.raises(ValueError, match="not an item of Flex 'outer'"):
        s.to_wire()
    assert x.node.parent is inner.node and x.node.layout_item == {"grow": 1.0}


def _path_with_a_part():
    part = rect(key="c")
    path = rect(key="p")
    path.add(part)  # a path does not own its members: both are items of a container
    return path, part


def _in_a_vgroup(path):
    from palladion.mobject import VGroup

    return VGroup(path)


@pytest.mark.parametrize("chain", [lambda row, c: row.remove(c), lambda row, c: row.add(c)], ids=["remove", "add"])
def test_a_part_of_a_member_that_does_not_own_its_members_is_named_as_one_held_through_it(chain) -> None:
    """The walk is the membership's own (`family_nodes`): through a collection with no
    node, and through a handle with a node that does not own its members."""
    path, part = _path_with_a_part()
    member = _in_a_vgroup(path)
    row = Flex(member, rect(key="q"), key="row")
    message = r"VMobject 'c' is an item of Flex 'row' through .*one by one"
    with pytest.raises(ValueError, match=message):
        chain(row, part)
    assert row.submobjects[0] is member and len(row.submobjects) == 2
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(chain(row.animate, part))
    with pytest.raises(ValueError, match=message):
        s.to_wire()
    assert part.node.layout_item is None


def test_an_index_is_refused_while_a_member_does_not_own_its_members() -> None:
    path, part = _path_with_a_part()
    row = Flex(_in_a_vgroup(path), rect(key="q"), key="row")
    with pytest.raises(ValueError, match=r"VGroup.*one by one|not one over the items"):
        row.invert()


def test_a_path_with_its_parts_is_one_item_an_index_counts_once() -> None:
    path, part = _path_with_a_part()
    q = rect(key="q")
    row = Flex(path, q, key="row")
    row.invert()
    assert row.submobjects == [q, path]
    assert [c.type_name for c in row.node.children] == [q.node.type_name, "VMobject"]
    assert row.node.children[1].children == [path.node, part.node]


def test_a_value_changed_after_the_hand_over_is_not_read_again() -> None:
    gap = np.array([0.5])
    row = Flex(*keyed("a", "b"), key="row")

    def key(m):
        gap[0] = 7.0  # at the compile, after the hand-over checked it
        return m.node.key

    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.sort(submob_func=key), row.animate.layout(gap=gap))
    assert Package(s.to_wire()).poses()[1].sets == {"row": {"gap": 0.5}}
    gap[0] = 9.0
    assert Package(s.to_wire()).poses()[1].sets == {"row": {"gap": 0.5}}


def test_a_container_its_own_sort_key_captures_is_collected_with_its_scene() -> None:
    import gc
    import weakref

    def build():
        row = Flex(*keyed("a", "b"), key="row")
        s = TL.Scene(fps=30)
        s.add(row)
        s.timeline = TL.Sequential(row.animate.sort(submob_func=lambda m: row.submobjects.index(m)))
        s.to_wire()
        return weakref.ref(row)

    ref = build()
    gc.collect()
    assert ref() is None


def test_a_sort_key_that_is_not_callable_is_refused_where_it_is_written() -> None:
    a, x = keyed("a", "x")
    row = Flex(a, key="row")
    with pytest.raises(TypeError, match=r"submob_func is a function of the item, not 3"):
        row.animate.add(x).sort(submob_func=3)
    assert row.submobjects == [a] and x.node.parent is None


# -- V3's builder, as it binds a container (task 9) ------------------------------------------------------

def test_two_animated_adds_adopt_in_the_order_written() -> None:
    a, x, y = keyed("a", "x", "y")
    row = Flex(a, key="row")
    p, _, _ = wired(row, timeline=TL.Sequential(row.animate.add(x), row.animate.add(y)))
    assert row.submobjects == [a, x, y] and p.children("row") == ["a", "x", "y"]
    assert (p.flow("row", 1), p.flow("row")) == (["a", "x"], ["a", "x", "y"])


def test_a_released_item_stays_out_of_its_containers_later_introduction() -> None:
    from palladion.animation import FadeIn

    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    _, model, _ = wired(row, timeline=TL.Sequential(row.animate.remove(b), FadeOut(row), TL.Wait(1), FadeIn(row)))
    assert model.clips(model.node("a"), P.Visible)[-1].end == (1.0,)
    assert model.clips(model.node("b"), P.Visible)[-1].end == (0.0,)
    x = rect(key="x")  # a released nested container comes back with what it still holds
    inner = Flex(x, key="inner")
    outer = Flex(rect(key="o"), inner, key="outer")
    _, model, _ = wired(outer, timeline=TL.Sequential(outer.animate.remove(inner), TL.Wait(1), FadeIn(inner)))
    assert model.clips(model.node("x"), P.Visible)[-1].end == (1.0,)


def test_a_release_pinned_before_the_containers_introduction_holds_and_one_beside_it_is_refused() -> None:
    from palladion.animation import FadeIn

    def model(back):
        a, b = keyed("a", "b")
        row = Flex(a, b, key="row")
        return wired(row, timeline=TL.Parallel(row.animate.remove(b).at(0.0), FadeIn(row).at(back)))[1]

    apart = model(3.0)
    assert apart.clips(apart.node("b"), P.Visible)[-1].end == (0.0,)
    with pytest.raises(NotImplementedError, match="write the two in a Sequential"):
        model(0.5)


def test_a_box_read_of_an_item_the_chain_adopts_after_the_containers_move_is_refused() -> None:
    from palladion.theme.constants import ORIGIN, RIGHT

    a, x = keyed("a", "x")
    row = Flex(a, key="row")
    with pytest.raises(NotImplementedError, match=r"reads the box of <VMobject key='x'> after its owner <Flex"):
        row.animate.add(x).shift(RIGHT).next_to(ORIGIN, RIGHT, buff=0, index_of_submobject_to_align=1)


@pytest.mark.parametrize("chain, member", [(lambda row, p: row.add(p), False), (lambda row, p: row.remove(p), True),
                                           (lambda row, p: row.insert(0, p), False),
                                           (lambda row, p: row.add_to_back(p), False)],
                         ids=["add", "remove", "insert", "add_to_back"])
def test_a_pose_joins_or_removes_a_path_with_its_parts_as_one_item(chain, member) -> None:
    path, part = _path_with_a_part()
    row = Flex(rect(key="a"), *([path] if member else []), key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = chain(row.animate, path)
    (pose,) = Package(s.to_wire()).poses()
    assert path.node.parent is part.node.parent and path.node.parent.type_name == "VMobject"
    assert path.node.parent.parent is row.node and path.node.layout_item is None and part.node.layout_item is None
    assert [m["in_flow"] for m in pose.sets.values() if "in_flow" in m] == [not member]
