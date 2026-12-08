"""A container's family methods on `.animate` (C3 V8, M3; Z6): one key pose per animation,
declared through `Scene.layout_pose` with the animation's interval and rate; the tree does
not change in time; order in a pose is absolute; presence follows the method.

V3's builder hands the container its calls without the scene the pose is declared on;
`seam` (conftest.py) stands for the one-line change that passes it (`scene=compiler.core`),
so these tests show what the container emits once the seam has it. Without it the pose says what it
needs (`test_without_the_seam_a_pose_says_what_it_needs`)."""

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


pytestmark = pytest.mark.usefixtures("seam")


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
    assert model.clips(model.node("a"), P.FillOpacity) and model.clips(model.node("b"), P.FillOpacity)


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
    assert pose.sets == {"x": {"in_flow": True}}  # last in node order and in the flow: no order needed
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
    assert [q.sets for q in p.poses()] == [{"b": {"in_flow": False}}, {"b": {"in_flow": True}}]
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
    (lambda row, a: row.animate.layout(colour=1), ValueError, r"row\.animate\.layout\(\.\.\.\) takes direction"),
    (lambda row, a: row.animate.layout(a, order=1), ValueError, r"not a member.*row\.reorder"),
    (lambda row, a: row.animate.invert(recursive=True), ValueError, "a pose is one container's"),
    (lambda row, a: row.animate.shuffle(True), ValueError, "a pose is one container's"),
    (lambda row, a: row.animate.shuffle(seed="x"), TypeError, "a seed is a whole number"),
    (lambda row, a: row.animate.insert(a), TypeError, r"insert\(\) missing 1 required positional argument"),
    (lambda row, a: row.animate.add(3), TypeError, "is a int: an item of a pose is a handle"),
    (lambda row, a: row.animate.layout(3, grow=1), TypeError, "is a int: an item of a pose is a handle"),
])
def test_a_call_a_pose_cannot_take_is_refused_at_the_hand_over(make, error, message) -> None:
    a = rect(key="a")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(make(row, a))
    with pytest.raises(error, match=message):
        s.to_wire()
    assert row.submobjects == [a] and a.node.layout_item is None


def test_without_the_seam_a_pose_says_what_it_needs(monkeypatch) -> None:
    monkeypatch.undo()
    row = Flex(*keyed("a"), key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.layout(gap=1.0))
    with pytest.raises(NotImplementedError, match=r"row\.animate\.layout\(\.\.\.\).*scene=compiler\.core"):
        s.to_wire()
