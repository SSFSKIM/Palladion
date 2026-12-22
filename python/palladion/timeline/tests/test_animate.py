"""`mob.animate` (C3 AD5, AD7): a change from the state when it starts, as the wire's
clips say it (`wiremodel.py` evaluates them, captured reads from the object's points
under its evaluated transform), against Manim's arithmetic on the points."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear, smooth
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, GREEN, RED, WHITE

from .wiremodel import Model

P = fb.PropertyId
FLICKS = 705_600_000


def square(side=1.0, at=(0.0, 0.0)) -> M.VMobject:
    x, y = at
    return M.VMobject().set_points_as_corners(
        [[x, y, 0], [x + side, y, 0], [x + side, y + side, 0], [x, y + side, 0], [x, y, 0]])


class Played:
    """A scene's wire, its intervals laid out back to back from their preferred lengths
    in the order given, and the state of its paths at a frame."""

    def __init__(self, scene: TL.Scene, *leaves):
        self.scene, self.model = scene, Model(scene.to_wire())
        t = self.model.comp.Timing()
        fps = scene.frame_rate
        self.spans, at = {}, 0
        for leaf in leaves:
            i = self.model.labels.index(leaf)
            n = int(t.Intervals(i).Preferred() * fps / FLICKS)
            self.spans[i] = (at, at + n)
            at += n
        self.order = _preorder(scene)

    def index(self, handle) -> int:
        """The node's index in the wire: the emitter writes the tree in preorder; a node the
        compile put on the scene (a tracker) is found by its key."""
        if handle.node in self.order:
            return self.order.index(handle.node)
        return self.model.node(handle.key)

    def prop(self, handle, prop: int, frame, *, left: bool = False) -> tuple:
        from palladion.core.nodes import UNSET

        return self.model.value(self.index(handle), prop, frame, self.spans, unset=UNSET[prop], reads=self._reads,
                                left=left)

    def points(self, handle, frame, *, left: bool = False) -> np.ndarray:
        """The path's points in the scene at `frame`: its base points under the evaluated
        transform (the base transform is the identity, so its points are local)."""
        local = self.local[id(handle)]
        t = np.array(self.prop(handle, P.Translation, frame, left=left))
        a = self.prop(handle, P.Angle, frame, left=left)[0]
        s = np.array(self.prop(handle, P.Scale, frame, left=left))
        R = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
        return t + (local * s) @ R.T

    def _reads(self, frame, node, channel, prop, comp, captured, left=False):
        h = self.by_node[node]
        if channel == fb.ReadChannel.Property:
            return self.prop(h, prop, frame, left=left)[comp]
        if channel == fb.ReadChannel.World:  # T · Rz(angle) · S, column-major
            t = self.prop(h, P.Translation, frame, left=left)
            a = self.prop(h, P.Angle, frame, left=left)[0]
            sc = self.prop(h, P.Scale, frame, left=left)
            M = np.identity(4)
            M[:3, :3] = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]) * sc
            M[:3, 3] = t
            return M[comp % 4, comp // 4]
        assert channel in (fb.ReadChannel.AnchorBox, fb.ReadChannel.PointsBox)
        p = self.points(h, frame, left=left)
        return (p.min(axis=0) if comp < 3 else p.max(axis=0))[comp % 3]

    def watch(self, *handles) -> Played:
        """`handles`' paths have their base points local (a translation of numbers folded
        into them; one of expressions is the base translation the model evaluates)."""
        self.local = {id(h): h._pts.copy() for h in handles if hasattr(h, "_pts")}
        self.by_node = {self.index(h): h for h in handles}
        for h in handles:
            assert tuple(h.node.scale) == (1.0, 1.0, 1.0)
        return self


def _preorder(scene) -> list:
    order, stack = [], [scene.root]
    while stack:
        x = stack.pop()
        order.append(x)
        stack.extend(reversed(x.children))
    return order


def played(sq, *anims, fps=30, keys=None):
    s = TL.Scene(fps=fps)
    s.add(*sq)
    keys = keys or [f"a{i}" for i in range(len(anims))]
    for a, k in zip(anims, keys, strict=True):
        a.key = k
    s.timeline = TL.Sequential(*anims)
    return Played(s, *keys).watch(*sq)


def test_a_scale_by_2_then_by_3_ends_at_6() -> None:
    sq = square(at=(1.0, 0.5))
    c = sq.get_center()
    pl = played([sq], sq.animate.scale(2), sq.animate(run_time=0.5).scale(3))
    assert pl.prop(sq, P.Scale, 45) == pytest.approx((6.0, 6.0, 6.0))  # Manim scales z too
    expected = c + 6 * (pl.local[id(sq)] - c)
    np.testing.assert_allclose(pl.points(sq, 45), expected, atol=1e-12)
    # half way through the second: Manim's straight lines from what the first left
    mid = c + 2 * (pl.local[id(sq)] - c)
    r = smooth(0.5)
    np.testing.assert_allclose(pl.points(sq, 30 + 7.5), mid + r * ((c + 3 * (mid - c)) - mid), atol=1e-12)


def test_a_chain_is_one_change_and_each_method_reads_what_the_one_before_left() -> None:
    sq = square()
    other = square(at=(3.0, 0.0))
    anim = sq.animate(rate_func=linear).shift(C.UP).scale(2).next_to(other, C.RIGHT)
    pl = played([sq, other], anim)
    got = pl.points(sq, 30)
    ref = pl.local[id(sq)] + C.UP
    cc = ref.mean(axis=0) * 0 + (ref.min(axis=0) + ref.max(axis=0)) / 2
    ref = cc + 2 * (ref - cc)
    target = np.array([4.0, 0.5, 0.0]) + C.RIGHT * C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER
    ref = ref + (target - np.array([ref[:, 0].min(), (ref[:, 1].min() + ref[:, 1].max()) / 2, 0.0]))
    np.testing.assert_allclose(got, ref, atol=1e-12)
    start = pl.local[id(sq)]
    np.testing.assert_allclose(pl.points(sq, 12), start + 0.4 * (ref - start), atol=1e-12)


def test_a_turn_turns_the_object_and_ends_where_manims_does() -> None:
    sq = square(at=(1.0, 0.0))
    pl = played([sq], sq.animate(rate_func=linear).rotate(math.pi / 2))
    local = pl.local[id(sq)]
    c = (local.min(axis=0) + local.max(axis=0)) / 2
    R = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1.0]])
    np.testing.assert_allclose(pl.points(sq, 30), c + (local - c) @ R.T, atol=1e-12)
    a = math.pi / 4  # half way: turned by half, about the centre (Manim cuts the chord)
    R2 = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1.0]])
    np.testing.assert_allclose(pl.points(sq, 15), c + (local - c) @ R2.T, atol=1e-12)


def test_a_turn_and_a_scale_about_another_point_reach_manims_end() -> None:
    sq = square()
    anim = sq.animate(rate_func=linear).scale(0.5).rotate(1.0, about_point=(2.0, 0.0, 0.0)) \
        .scale(3, about_point=C.UP).shift(C.LEFT)
    pl = played([sq], anim)
    local = pl.local[id(sq)]
    R = np.array([[math.cos(1.0), -math.sin(1.0), 0], [math.sin(1.0), math.cos(1.0), 0], [0, 0, 1.0]])
    c = (local.min(axis=0) + local.max(axis=0)) / 2
    ref = c + 0.5 * (local - c)
    ref = np.array([2.0, 0, 0]) + (ref - np.array([2.0, 0, 0])) @ R.T
    ref = C.UP + 3 * (ref - C.UP) + C.LEFT
    np.testing.assert_allclose(pl.points(sq, 30), ref, atol=1e-12)


def test_a_lag_ratio_over_a_groups_members() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    g = M.VGroup(a, b)
    pl = played([a, b], g.animate(rate_func=linear, lag_ratio=0.5).shift(C.UP))
    # member k's progress is the rate of p · 1.5 - k · 0.5, clipped (Manim's get_sub_alpha)
    for frame in (0, 10, 15, 20, 30):
        p = frame / 30
        for k, h in enumerate((a, b)):
            r = min(max(p * 1.5 - 0.5 * k, 0.0), 1.0)
            np.testing.assert_allclose(pl.points(h, frame), pl.local[id(h)] + r * C.UP, atol=1e-12)


def test_paint_is_a_tween_from_the_current_value() -> None:
    sq = square()
    pl = played([sq], sq.animate.set_fill(RED, opacity=0.5))
    (clip,) = pl.model.clips(pl.index(sq), P.FillColor)
    assert clip.kind == "tween" and clip.start is None
    assert pl.prop(sq, P.FillOpacity, 30) == pytest.approx((0.5,))
    assert pl.prop(sq, P.FillColor, 30) == pytest.approx(tuple(RED))


def test_animation_arguments_come_once_before_the_methods() -> None:
    sq = square()
    with pytest.raises(ValueError, match="passed before accessing methods"):
        sq.animate.shift(C.UP)(run_time=2)
    with pytest.raises(ValueError, match="only be passed once"):
        sq.animate(run_time=2)(rate_func=linear)
    with pytest.raises(AttributeError):
        sq.animate.no_such_method(1)


@pytest.mark.parametrize("write, match", [
    (lambda sq: sq.animate.get_start(), "reads the points"),
    (lambda sq: sq.animate.apply_function(lambda p: p), "a map of the points.*ApplyPointwiseFunction"),
    (lambda sq: sq.animate.rotate(1.0, C.UP), "about an axis other than OUT"),
    (lambda sq: sq.animate.set_z_index(2), "z_index"),
    (lambda sq: sq.animate.rotate(0.5).stretch(2, 0, about_point=C.ORIGIN), "shear"),
], ids=["a point read", "a function of the points", "a turn out of the plane",
        "z_index", "a stretch after a turn"])
def test_what_is_not_a_value_of_progress_is_refused_at_the_authors_line(write, match) -> None:
    sq = square()
    with pytest.raises((NotImplementedError, TypeError), match=match):
        write(sq)


def _bounds_centre(p: np.ndarray) -> np.ndarray:
    return (p.min(axis=0) + p.max(axis=0)) / 2


def _turn(p, a, about):
    R = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1.0]])
    return about + (p - about) @ R.T


def lopsided() -> M.VMobject:
    """An asymmetric path: the box of it turned is not the turn of its box."""
    return M.VMobject().set_points_as_corners([[0, 0, 0], [3, 0, 0], [0.5, 1, 0], [0, 0, 0]])


@pytest.mark.parametrize("make", [square, lopsided], ids=["a square", "an asymmetric path"])
def test_a_scale_after_a_turn_is_about_the_centre_of_the_turned_anchors(make) -> None:
    sq = make()
    before = sq.animate(rate_func=linear).shift(C.RIGHT + 0.5 * C.UP).scale(1.5)  # a start state of a clip's
    anim = sq.animate(rate_func=linear).rotate(0.7).scale(2).next_to(square(at=(-4.0, -3.0)), C.UP)
    other = anim._handles()[1]
    pl = played([sq, other], before, anim)
    local = pl.local[id(sq)]
    anchors = lambda p: np.array([q for i, q in enumerate(p) if i % 4 in (0, 3)])  # noqa: E731
    ref = local + C.RIGHT + 0.5 * C.UP
    c = _bounds_centre(anchors(ref))
    ref = c + 1.5 * (ref - c)
    np.testing.assert_allclose(pl.points(sq, 30), ref, atol=1e-12)
    ref = _turn(ref, 0.7, _bounds_centre(anchors(ref)))
    c = _bounds_centre(anchors(ref))
    ref = c + 2 * (ref - c)
    o = pl.local[id(other)]
    target = np.array([(o[:, 0].min() + o[:, 0].max()) / 2, o[:, 1].max(), 0.0]) \
        + C.UP * C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER
    a = anchors(ref)
    ref = ref + target - np.array([(a[:, 0].min() + a[:, 0].max()) / 2, a[:, 1].min(), 0.0])
    np.testing.assert_allclose(pl.points(sq, 60), ref, atol=1e-12)


def test_animated_membership_of_a_plain_collection_names_add_and_fadein() -> None:
    g = M.VGroup(square())
    with pytest.raises(TypeError, match=r"Add\(x\).*FadeIn\(x\)"):
        g.animate.add(square())
    with pytest.raises(TypeError, match=r"FadeOut\(x\)"):
        g.animate.remove(g[0])


def test_animated_removal_from_a_collection_names_a_remedy_that_builds() -> None:
    """The first remedy `.animate.remove(x)`'s refusal words, applied as worded, builds."""
    import re

    from palladion.animation import FadeOut

    x, y = square(), square(at=(2.0, 0.0))
    g = M.VGroup(x, y)
    with pytest.raises(TypeError) as e:
        g.animate.remove(x)
    remedy = re.search(r"`(FadeOut\(x[^`]*)`", str(e.value)).group(1)
    assert remedy == "FadeOut(x, run_time=0)"
    s = TL.Scene(fps=30)
    s.add(g)
    s.timeline = TL.Sequential(TL.Wait(1), eval(remedy))
    s.to_wire()


def test_a_base_edit_after_the_timeline_names_the_animate_form() -> None:
    sq = square()
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Sequential(sq.animate.shift(C.UP))
    with pytest.raises(DiagnosticError, match=r"mob\.animate\.scale\(\.\.\.\)") as e:
        sq.scale(2)
    assert e.value.code == "BASE_EDIT_AFTER_TIMELINE"
    assert e.value.file == __file__


# -- the layout seam (V8): a stub container ----------------------------------------------------
class StubContainer(M.Owner):
    """Stands for V8's container: `add` and `layout` under `.animate` are one key pose."""

    def __init__(self, *members):
        from palladion.core import Group

        super().__init__(Group(), *members)
        self.calls = []

    def _layout_method(self, name: str) -> bool:
        return name in ("add", "remove", "layout")

    def _layout_presence(self, name, args, kwargs):
        self.calls.append(("presence", name))
        if name == "add":
            return list(args), []
        if name == "remove":
            return [], list(args)
        return [], []

    def _layout_adopt(self, calls):
        self.calls.append(("adopt", [c[0] for c in calls]))
        for name, args, _ in calls:
            if name == "add":
                self.add(*args)

    def _layout_pose(self, calls, *, interval, rate_func, site, scene=None):
        self.calls.append(("pose", [c[0] for c in calls], interval, rate_func, site, scene))
        if not getattr(self, "posed", False):
            raise NotImplementedError("layout poses land with V8's schema")


class PosedContainer(StubContainer):
    """A container whose pose is written (as V8's will be once the schema has it)."""

    posed = True


class FailingContainer(StubContainer):
    def _layout_adopt(self, calls):
        super()._layout_adopt(calls)  # members change, then the hook fails
        raise RuntimeError("the container refuses")


def test_the_builder_hands_a_containers_posed_calls_to_it() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    box = StubContainer(old)
    s = TL.Scene(fps=30)
    s.add(box)
    anim = box.animate(rate_func=linear).add(new).layout(gap=0.2)
    line = anim.site
    s.timeline = TL.Sequential(anim)
    assert anim.introduces_at_end() == [(new, None)] and anim.removes() == []
    with pytest.raises(NotImplementedError, match="layout poses"):
        s.to_wire()
    adopt = [c for c in box.calls if c[0] == "adopt"]
    pose = [c for c in box.calls if c[0] == "pose"]
    assert adopt == [("adopt", ["add", "layout"])]
    (_, names, interval, rate_func, site, scene), = pose
    assert names == ["add", "layout"] and rate_func is linear and site == line
    assert interval is not None and scene is s.core  # the pose is declared on the core scene
    assert not any(m is new for m in box.submobjects)  # the compile failed: the adoption is undone


class RefusingContainer(StubContainer):
    def _layout_presence(self, name, args, kwargs):
        if name == "remove":
            raise ValueError("not a member")
        return super()._layout_presence(name, args, kwargs)


def test_a_posed_call_refused_at_the_authors_line_is_not_recorded() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    box = RefusingContainer(old)
    anim = box.animate.add(new)
    with pytest.raises(ValueError, match="not a member"):
        anim.remove(square())
    assert [c[0] for c in anim._calls] == ["add"] and [c[0] for c in anim._layout_calls] == ["add"]


class LayoutStub(PosedContainer, M.LayoutOwner):
    """A layout container (its slots are translations) whose pose is written."""


def _in_parallel(s, *spans) -> Played:
    """`s`'s wire with each keyed leaf at its (start, end) frames, run side by side."""
    pl = Played(s)
    pl.spans = {pl.model.labels.index(k): span for k, span in spans}
    return pl


@pytest.mark.parametrize("container_scale", [1.0, 2.0])
def test_an_item_of_a_layout_container_moves_by_animate_on_top_of_the_pose(container_scale) -> None:
    a, b = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a, b)
    row.node.scale = (container_scale,) * 3
    s = TL.Scene(fps=30)
    s.add(row)
    pose = row.animate(run_time=1).layout(direction="column")
    move = a.animate(run_time=2, rate_func=linear).shift(0.5 * C.RIGHT)
    pose.key, move.key = "pose", "move"
    s.timeline = TL.Parallel(pose, move)
    pl = _watching_container(_in_parallel(s, ("pose", (0, 30)), ("move", (0, 60))).watch(a, b), row)
    base = np.array(a.node.translation, dtype=float)
    for frame, r in ((0, 0.0), (30, 0.5), (60, 1.0)):  # the item's own translation, in the container's units
        np.testing.assert_allclose(pl.prop(a, P.Translation, frame), base + r * 0.5 / container_scale * C.RIGHT,
                                   atol=1e-12)
    assert [c[0] for c in row.calls if c[0] == "pose"] == ["pose"]


def test_the_engine_moves_a_layout_item_inside_its_scaled_container(pld_ir) -> None:
    a, b = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a, b)
    row.node.scale = (2.0, 2.0, 2.0)
    s = TL.Scene(fps=30)
    s.add(row)
    pose = row.animate(run_time=1).layout(direction="column")
    move = a.animate(run_time=2, rate_func=linear).shift(0.5 * C.RIGHT)
    pose.key, move.key = "pose", "move"
    s.timeline = TL.Parallel(pose, move)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = _watching_container(_in_parallel(s, ("pose", (0, 30)), ("move", (0, 60))).watch(a, b), row)
    engine_agrees(pld_ir, pl, [a, b], (15, 30, 45, 60))  # one map V (the container's scale) at every frame


def _watching_container(pl: Played, row) -> Played:
    """The container's world is read by the move (its scale is not 1, so it is not `watch`ed)."""
    pl.by_node[pl.index(row)] = row
    return pl


def test_a_layout_items_move_is_converted_by_the_container_as_it_stands_at_the_start() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    move = a.animate(rate_func=linear).shift(C.RIGHT)  # written before a is an item, and before the scale
    row = LayoutStub(a, b)
    row.node.scale = (2.0, 2.0, 2.0)
    s = TL.Scene(fps=30)
    s.add(row)
    move.key = "move"
    s.timeline = move
    pl = _watching_container(Played(s, "move").watch(a, b), row)
    base = np.array(a.node.translation, dtype=float)
    np.testing.assert_allclose(pl.prop(a, P.Translation, 30), base + 0.5 * C.RIGHT, atol=1e-12)


def test_a_layout_items_move_reads_a_container_scaled_by_an_earlier_clip() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a, b)
    s = TL.Scene(fps=30)
    s.add(row)
    grow = row.animate(rate_func=linear).scale(2.0, about_point=C.ORIGIN)
    move = a.animate(rate_func=linear).shift(C.RIGHT)
    grow.key, move.key = "grow", "move"
    s.timeline = TL.Sequential(grow, move)
    pl = _watching_container(Played(s, "grow", "move").watch(a, b), row)
    base = np.array(a.node.translation, dtype=float)
    np.testing.assert_allclose(pl.prop(a, P.Translation, 60), base + 0.5 * C.RIGHT, atol=1e-12)


def test_the_engine_moves_a_layout_item_by_its_scene_vector_after_the_container_grew(pld_ir) -> None:
    a, b = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a, b)
    s = TL.Scene(fps=30)
    s.add(row)
    grow = row.animate(rate_func=linear).scale(2.0, about_point=C.ORIGIN)
    move = a.animate(rate_func=linear).shift(C.RIGHT)
    grow.key, move.key = "grow", "move"
    s.timeline = TL.Sequential(grow, move)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr

    def centre_x(frame):
        da, _ = _draws(pld_ir, frame)
        return (_affine(da) @ [0.5, 0.5, 1.0])[0]

    unit = _affine(_draws(pld_ir, 0)[1])[0, 0]  # frame units per scene unit (b's side is 1 at frame 0)
    assert (centre_x(60) - centre_x(30)) / unit == pytest.approx(1.0, abs=1e-5)


def test_a_move_through_an_unregistered_core_parent_stays_refused() -> None:
    from palladion.core import Group

    a = square()
    g = Group()
    g.scale = (2.0, 2.0, 2.0)
    g.add(a.node)
    s = TL.Scene(fps=30)
    s.add(M.Mobject(g))
    s.timeline = a.animate.shift(C.RIGHT)
    with pytest.raises(NotImplementedError, match="not available yet"):
        s.to_wire()


def test_a_layout_items_move_in_a_container_the_timeline_introduces_is_converted() -> None:
    from palladion.animation import FadeIn

    a, b = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a, b)
    row.node.scale = (2.0, 2.0, 2.0)
    a.node.key, b.node.key, row.node.key = "a", "b", "row"  # found by key: the timeline puts them on the scene
    s = TL.Scene(fps=30)
    fade, move = FadeIn(row, key="in"), a.animate(rate_func=linear, key="move").shift(C.RIGHT)
    s.timeline = TL.Sequential(fade, move)
    pl = _watching_container(Played(s, "in", "move").watch(a, b), row)
    base = np.array(a.node.translation, dtype=float)
    np.testing.assert_allclose(pl.prop(a, P.Translation, 60), base + 0.5 * C.RIGHT, atol=1e-12)


def test_a_move_of_a_part_of_an_owner_the_timeline_introduces_is_converted() -> None:
    from palladion.animation import FadeIn

    a = square()
    w = M.InWorld(a)
    w.node.scale = (2.0, 2.0, 2.0)
    a.node.key, w.node.key = "a", "w"  # found by key: the timeline puts them on the scene
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(FadeIn(w, key="in"), a.animate(rate_func=linear, key="move").shift(C.RIGHT))
    pl = _watching_container(Played(s, "in", "move").watch(a), w)
    np.testing.assert_allclose(pl.prop(a, P.Translation, 45), 0.25 * C.RIGHT, atol=1e-12)


def test_a_move_inside_a_collapsed_container_is_refused() -> None:
    a = square()
    row = LayoutStub(a)
    row.node.scale = (0.0, 1.0, 1.0)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = a.animate.shift(C.RIGHT)
    with pytest.raises(NotImplementedError, match="collapsed"):
        s.to_wire()


def test_a_move_inside_a_container_collapsed_by_a_clip_is_refused_naming_it() -> None:
    # through the container's singular map the move has no measure: never a silent 0 (nor
    # a non-finite one)
    a, b = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a, b)
    s = TL.Scene(fps=30)
    s.add(row)
    squash = row.animate(rate_func=linear, key="squash").stretch(0.0, 0, about_point=C.ORIGIN)
    move = a.animate(rate_func=linear, key="move").shift(C.RIGHT)
    s.timeline = TL.Sequential(squash, move)
    with pytest.raises(NotImplementedError, match="collapsed to a scale of 0 by AnimationBuilder 'squash'"):
        s.to_wire()


def test_a_turn_or_scale_of_a_layout_item_under_animate_stays_refused() -> None:
    a = square()
    row = LayoutStub(a)
    s = TL.Scene(fps=30)
    s.add(row)
    with pytest.raises((NotImplementedError, TypeError), match="layout"):
        s.timeline = a.animate.scale(2.0)
        s.to_wire()


def test_a_move_of_a_part_inside_another_owner_is_converted() -> None:
    a = square()
    w = M.InWorld(a)
    w.node.scale = (2.0, 2.0, 2.0)
    s = TL.Scene(fps=30)
    s.add(w)
    s.timeline = a.animate(rate_func=linear, key="move").shift(C.RIGHT)
    pl = _watching_container(Played(s, "move").watch(a), w)
    np.testing.assert_allclose(pl.prop(a, P.Translation, 30), 0.5 * C.RIGHT, atol=1e-12)


# -- trackers, live reads, always ----------------------------------------------------------------
def test_a_tracker_moves_from_its_value_when_the_animation_starts() -> None:
    t = M.ValueTracker(1)
    sq = square()
    sq.shift(C.RIGHT * t.get_value())  # the base reads the tracker: x follows it
    assert t.base == 1.0
    pl = played([sq, t], t.animate(rate_func=linear).set_value(3), t.animate(rate_func=linear).increment_value(2))
    tx = [pl.prop(t, P.Value, k)[0] for k in (0, 15, 30, 45, 60)]
    assert tx == pytest.approx([1.0, 2.0, 3.0, 4.0, 5.0])
    np.testing.assert_allclose(pl.points(sq, 45), pl.local[id(sq)] + 4.0 * C.RIGHT, atol=1e-12)


def test_a_trackers_value_is_never_a_number_in_python() -> None:
    t = M.ValueTracker(2)
    with pytest.raises(DiagnosticError) as e:
        float(t.get_value())
    assert e.value.code == "TIME_VARYING_READ"
    t += 3
    assert t.base == 5.0
    z = M.ComplexValueTracker(1 + 2j)
    assert z.base == 1 + 2j
    assert (z.get_value() * 1j).real is not None


def test_a_tracker_only_animated_is_put_on_the_scene() -> None:
    t = M.ValueTracker(0, key="t")
    s = TL.Scene(fps=30)
    anim = t.animate.set_value(1)
    anim.key = "a"
    s.timeline = TL.Sequential(anim)
    pl = Played(s, "a").watch(t)
    assert pl.prop(t, P.Value, 30)[0] == pytest.approx(1.0)


def test_always_anchors_one_object_to_another_at_every_instant() -> None:
    a, b = square(), square(at=(3.0, 0.0))
    a.always.next_to(b, C.UP)
    pl = played([a, b], b.animate(rate_func=linear).shift(2 * C.RIGHT))
    for k in (0, 10, 30):
        pb = pl.points(b, k)
        pa = pl.points(a, k)
        assert pa[:, 1].min() == pytest.approx(pb[:, 1].max() + C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)
        assert (pa[:, 0].min() + pa[:, 0].max()) / 2 == pytest.approx((pb[:, 0].min() + pb[:, 0].max()) / 2)


def test_live_reads_are_expressions_and_live_edits_are_refused() -> None:
    sq = square()
    c = sq.live.get_center()
    assert all(hasattr(x, "op") for x in c[:2])
    with pytest.raises(TypeError, match="live"):
        sq.live.shift(C.UP)
    with pytest.raises(TypeError, match="live"):
        sq.live.set_color(RED)


# -- the engine evaluates the clips as the model does --------------------------------------------
def _affine(draw) -> np.ndarray:
    import struct

    m = [struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] for v in draw["transform"]["m"]]
    return np.array([[m[0], m[2], m[4]], [m[1], m[3], m[5]], [0.0, 0.0, 1.0]])


def _draws(pld_ir, frame: int) -> list:
    import json
    import subprocess

    out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(frame)],
                         capture_output=True, text=True, check=True)
    return json.loads(out.stdout)["overlay"]["steps"][0]["draws"]


def engine_agrees(pld_ir, pl: Played, drawn: list, frames) -> None:
    """The engine's draws (in paint order, one per handle of `drawn`) map each path's
    local points to frame units; one affine map V of the scene's, fitted at frame 0,
    carries the model's points onto the engine's at every frame given (f32: 2e-4)."""
    def engine(frame):
        draws = _draws(pld_ir, frame)
        assert len(draws) == len(drawn)
        out = []
        for d, h in zip(draws, drawn, strict=True):
            loc = pl.local[id(h)]
            out.append((np.c_[loc[:, :2], np.ones(len(loc))] @ _affine(d).T)[:, :2])
        return np.concatenate(out)

    def model(frame):
        return np.concatenate([pl.points(h, frame)[:, :2] for h in drawn])

    m0 = model(0)
    V, *_ = np.linalg.lstsq(np.c_[m0, np.ones(len(m0))], engine(0), rcond=None)
    for frame in frames:
        want = model(frame)
        np.testing.assert_allclose(engine(frame), np.c_[want, np.ones(len(want))] @ V, atol=2e-4,
                                   err_msg=f"frame {frame}")


def test_the_engine_evaluates_a_chain_of_changes_as_the_model_does(pld_ir) -> None:
    sq = square(at=(1.0, 0.5))
    sq.set_fill(RED, opacity=1.0).set_stroke(width=0)
    other = square(at=(-3.0, -2.0)).set_stroke(opacity=0.0)  # read, not drawn
    anims = [sq.animate.scale(2), sq.animate(run_time=0.5).rotate(math.pi / 3).scale(1.5).shift(C.LEFT),
             sq.animate(rate_func=linear).next_to(other, C.UP)]
    s = TL.Scene(fps=30)
    s.add(other, sq)
    for k, a in enumerate(anims):
        a.key = f"a{k}"
    s.timeline = TL.Sequential(*anims)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, "a0", "a1", "a2").watch(sq, other)
    engine_agrees(pld_ir, pl, [sq], (7, 15, 30, 38, 45, 52, 60, 75))


def test_the_engine_evaluates_a_lagged_group_as_the_model_does(pld_ir) -> None:
    a, b = square(), square(at=(2.0, 0.0))
    for h in (a, b):
        h.set_fill(RED, opacity=1.0).set_stroke(width=0)
    s = TL.Scene(fps=30)
    s.add(a, b)
    g = TL.LaggedStart(a.animate.shift(C.UP), b.animate.scale(0.5).rotate(0.4), lag_ratio=0.5, key="g")
    s.timeline = g
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, "g").watch(a, b)
    engine_agrees(pld_ir, pl, [a, b], (5, 15, 22, 30, 40, 45))


def test_the_engine_evaluates_a_trackers_relative_changes_as_the_model_does(pld_ir) -> None:
    t = M.ValueTracker(1, key="t")
    sq = square()
    sq.set_fill(RED, opacity=1.0).set_stroke(width=0)
    sq.shift(C.RIGHT * t.get_value())
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Sequential(t.animate(rate_func=linear, key="i0").increment_value(2),
                               t.animate(key="i1").increment_value(-1))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, "i0", "i1").watch(sq, t)
    engine_agrees(pld_ir, pl, [sq], (10, 30, 40, 60))
    np.testing.assert_allclose(pl.points(sq, 60), pl.local[id(sq)] + 2.0 * C.RIGHT, atol=1e-12)


def test_a_member_an_animated_add_adopts_is_on_screen_from_the_pose_not_from_frame_0() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    old.node.key, new.node.key = "old", "new"
    box = PosedContainer(old)
    s = TL.Scene(fps=30)
    s.add(box)
    s.timeline = TL.Sequential(TL.Wait(1), box.animate.add(new))
    for _ in range(2):  # and again, once the container has adopted it
        model = Model(s.to_wire())
        i = model.node("new")
        assert model.base[(i, P.Visible)] == (0.0,)
        (step,) = model.clips(i, P.Visible)
        assert step.end == (1.0,)
        assert (model.node("old"), P.Visible) not in model.base or model.base[(model.node("old"), P.Visible)] == (1.0,)


def test_a_member_on_screen_before_a_container_adopts_it_keeps_its_presence() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    old.node.key, new.node.key = "old", "new"
    box = PosedContainer(old)
    s = TL.Scene(fps=30)
    s.add(box, new)
    s.timeline = TL.Sequential(TL.Wait(1), box.animate.add(new))
    model = Model(s.to_wire())
    i = model.node("new")
    assert model.base.get((i, P.Visible), (1.0,)) == (1.0,) and not model.clips(i, P.Visible)


class WrappingContainer(PosedContainer):
    """Stands for V8's item group (in the style of `test_membership._placing`): a
    collection it adds is laid out as one item, under a grouping owner it makes then, which
    settlement places in the collection's place."""

    def _placed_members(self) -> list:
        return [next((g for c, g in self.__dict__.get("_wrapped", ()) if c is m), m) for m in self._submobjects]

    def _layout_adopt(self, calls):
        import weakref

        from palladion.core import Group

        class Item(M.Owner):
            RIGID = False

        made = []
        for name, args, _ in calls:
            for c in (args if name == "add" else ()):
                if c.node is None:  # its group goes in its place first, then takes its members
                    g = Item(Group(type_name="Item", key="item"))
                    g._parents[id(self)] = weakref.ref(self)
                    self.__dict__.setdefault("_wrapped", []).append((c, g))
                    made.append((c, g))
        super()._layout_adopt(calls)
        for c, g in made:
            g.add(c)


def test_a_collection_on_screen_joined_on_animate_under_a_new_group_stays_drawn() -> None:
    old, a, b = square(), square(at=(2.0, 0.0)), square(at=(3.0, 0.0))
    old.node.key, a.node.key, b.node.key = "old", "a", "b"
    t = M.VGroup(a, b)
    box = WrappingContainer(old)
    s = TL.Scene(fps=30)
    s.add(box, t)
    s.timeline = TL.Sequential(TL.Wait(1), box.animate.add(t))
    model = Model(s.to_wire())
    (_, g), = box._wrapped
    assert a.node.parent is g.node and g.node.parent is box.node
    for k in ("item", "a", "b"):
        i = model.node(k)
        assert model.base.get((i, P.Visible), (1.0,)) == (1.0,) and not model.clips(i, P.Visible), k


def _joined(on: str, timeline_before=()):
    """`box.animate.add(VGroup(a, b))` after a Wait, with the scene holding the box and
    the members named in `on`: the model, and the group the container made."""
    old, a, b = square(), square(at=(2.0, 0.0)), square(at=(3.0, 0.0))
    old.node.key, a.node.key, b.node.key = "old", "a", "b"
    box = WrappingContainer(old)
    s = TL.Scene(fps=30)
    s.add(box, *[m for k, m in (("a", a), ("b", b)) if k in on])
    t = M.VGroup(a, b)
    s.timeline = TL.Sequential(*timeline_before, TL.Wait(1), box.animate.add(t))
    return Model(s.to_wire()), (a, b)


def _drawn_throughout(model, k) -> bool:
    i = model.node(k)
    return model.base.get((i, P.Visible), (1.0,)) == (1.0,) and not model.clips(i, P.Visible)


def _on_from_the_pose(model, k) -> bool:
    i = model.node(k)
    return model.base[(i, P.Visible)] == (0.0,) and [c.end for c in model.clips(i, P.Visible)] == [(1.0,)]


def test_members_on_screen_joined_in_a_new_collection_stay_drawn() -> None:
    # The collection is new and has no node: it draws nothing, so it hides none of them.
    model, _ = _joined("ab")
    assert all(_drawn_throughout(model, k) for k in ("item", "a", "b"))


def test_a_member_on_screen_beside_a_new_one_stays_drawn_and_the_new_one_waits_for_the_pose() -> None:
    model, _ = _joined("a")
    assert _drawn_throughout(model, "item") and _drawn_throughout(model, "a")
    assert _on_from_the_pose(model, "b")


def test_nested_groups_are_judged_once_each() -> None:
    # Fifty grouping owners nested over one member on screen: each is judged once, from
    # what it holds, not by walking everything below it again for each.
    from palladion.core import Group

    calls = []

    class Counted(M.Owner):
        RIGID = False

        def _placed_members(self) -> list:
            calls.append(self)
            return super()._placed_members()

    leaf = square()
    top = leaf
    for k in range(50):
        top = Counted(Group(type_name="Nest", key=f"n{k}"), top)
    box = PosedContainer(square())
    anim = box.animate.add(top)
    calls.clear()  # what building them asked
    anim._adopt(frozenset({id(leaf)}))
    assert anim._adopted == [] and len(calls) <= 6 * 50


def test_a_member_taken_off_earlier_keeps_its_own_presence_in_the_collection_on_screen() -> None:
    class FadeOut(TL.Animation):
        def removes(self):
            return list(self.mobjects)

    old, a, b = square(), square(at=(2.0, 0.0)), square(at=(3.0, 0.0))
    old.node.key, a.node.key, b.node.key = "old", "a", "b"
    box = WrappingContainer(old)
    t = M.VGroup(a, b)
    s = TL.Scene(fps=30)
    s.add(box, t)
    s.timeline = TL.Sequential(FadeOut(a), TL.Wait(1), box.animate.add(t))
    model = Model(s.to_wire())
    assert _drawn_throughout(model, "item") and _drawn_throughout(model, "b")
    i = model.node("a")  # off at its FadeOut, on again at the pose that adds it
    assert (i, P.Visible) not in model.base and [c.end for c in model.clips(i, P.Visible)] == [(0.0,), (1.0,)]


def test_a_group_over_members_none_on_screen_brings_them_on_at_the_pose() -> None:
    model, _ = _joined("")  # the group comes on as one item, with all it holds
    assert all(_on_from_the_pose(model, k) for k in ("item", "a", "b"))


def test_an_earlier_introduction_of_the_container_leaves_out_what_it_adopts_later() -> None:
    from palladion.animation import FadeIn

    old, new = square(), square(at=(2.0, 0.0))
    old.node.key, new.node.key = "old", "new"
    box = PosedContainer(old)
    s = TL.Scene(fps=30)
    pose = box.animate.add(new)
    pose.key = "pose"
    s.timeline = TL.Sequential(FadeIn(box, key="in"), TL.Wait(1, key="w"), pose)
    model = Model(s.to_wire())
    i = model.node("new")
    # its own presence, off until the pose's step: the owner's FadeIn does not bring it on
    assert model.base[(i, P.Visible)] == (0.0,)
    (step,) = model.clips(i, P.Visible)
    assert step.end == (1.0,)


@pytest.mark.parametrize("later", [False, True])
def test_an_introduction_of_the_container_includes_an_adopted_member_only_when_proved_after_the_pose(later) -> None:
    from palladion.animation import FadeIn

    class FadeOut(TL.Animation):
        def removes(self):
            return list(self.mobjects)

    old, new = square(), square(at=(2.0, 0.0))
    old.node.key, new.node.key = "old", "new"
    box = PosedContainer(old)
    s = TL.Scene(fps=30)
    if later:  # after the pose in a Sequential: the fade brings it back
        s.add(box)
        s.timeline = TL.Sequential(box.animate.add(new), FadeOut(box), FadeIn(box))
    else:  # earlier in the tree, later in time: the fade at 0 does not bring it on
        s.timeline = TL.Parallel(box.animate.add(new).at(2.0), FadeIn(box).at(0.0))
    model = Model(s.to_wire())
    i = model.node("new")
    assert model.base[(i, P.Visible)] == (0.0,)
    assert [c.end for c in model.clips(i, P.Visible)] == [(1.0,)] * (2 if later else 1)


def test_a_failing_adoption_leaves_the_members_as_they_were_and_fails_again() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    box = FailingContainer(old)
    s = TL.Scene(fps=30)
    s.add(box)
    s.timeline = TL.Sequential(box.animate.add(new))
    for _ in range(2):
        with pytest.raises(RuntimeError, match="refuses"):
            s.to_wire()
        assert box.submobjects == [old]


class UndoingContainer(StubContainer):
    """Its adoption returns the undo of that adoption (V8's layout settings on the items)."""

    def _layout_adopt(self, calls):
        super()._layout_adopt(calls)
        n = len([c for c in self.calls if c[0] == "adopt"])
        return lambda: self.calls.append(("undo", n))


def test_a_failed_compile_runs_the_undo_its_own_adoption_returned_once() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    box = UndoingContainer(old)
    s = TL.Scene(fps=30)
    s.add(box)
    anim = box.animate.add(new)
    s.timeline = TL.Sequential(anim)
    for n in (1, 2):
        with pytest.raises(NotImplementedError, match="layout poses"):
            s.to_wire()
        assert [c for c in box.calls if c[0] == "undo"][-1] == ("undo", n)
        assert box.submobjects == [old]
    assert len([c for c in box.calls if c[0] == "undo"]) == 2
    assert "_layout_undo" not in anim.__dict__


def test_a_copy_of_an_adopted_chain_holds_no_undo() -> None:
    box = UndoingContainer(square())
    anim = box.animate.add(square(at=(2.0, 0.0)))
    anim._adopt()
    assert anim.__dict__.get("_layout_undo") is not None and "_layout_undo" not in anim.copy().__dict__


def test_an_undo_that_raises_leaves_the_compiles_error_and_lets_go_of_the_rest() -> None:
    class BadUndo(UndoingContainer):
        def _layout_adopt(self, calls):
            super()._layout_adopt(calls)

            def undo():
                raise RuntimeError("undo broke")
            return undo

    first_old, first_new = square(), square(at=(2.0, 0.0))
    first, second = UndoingContainer(first_old), BadUndo(square(at=(0.0, 2.0)))
    s = TL.Scene(fps=30)
    s.add(first, second)
    a, b = first.animate.add(first_new), second.animate.add(square(at=(2.0, 2.0)))
    s.timeline = TL.Sequential(a, b)
    with pytest.raises(NotImplementedError, match="layout poses") as e:
        s.to_wire()
    assert any("undo broke" in n for n in getattr(e.value, "__notes__", []))
    assert first.submobjects == [first_old] and a._adopted is None and ("undo", 1) in first.calls


def test_a_compile_that_succeeds_keeps_its_adoption() -> None:
    old, new = square(), square(at=(2.0, 0.0))

    class Posed(UndoingContainer):
        posed = True

    box = Posed(old)
    s = TL.Scene(fps=30)
    s.add(box)
    anim = box.animate.add(new)
    s.timeline = TL.Sequential(anim)
    s.to_wire()
    assert not any(c[0] == "undo" for c in box.calls) and any(m is new for m in box.submobjects)
    assert "_layout_undo" not in anim.__dict__  # a compile that succeeded keeps no undo alive


def test_a_later_call_of_the_chain_reaches_what_an_earlier_call_adopted() -> None:
    x, y = square(), square(at=(2.0, 0.0))
    x.node.key, y.node.key = "x", "y"
    row = PosedContainer(y)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x).set_opacity(0.6).remove(y).set_opacity(0.2))
    model = Model(s.to_wire())
    # Manim's target copy holds x from the add on, and no longer y after the remove
    assert [c.end for c in model.clips(model.node("x"), P.FillOpacity)] == [(0.2,)]
    assert [c.end for c in model.clips(model.node("y"), P.FillOpacity)] == [(0.6,)]


def test_the_engine_builds_a_style_change_of_an_adopted_item(pld_ir) -> None:
    x, y = square(), square(at=(2.0, 0.0))
    row = PosedContainer(y)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(TL.Wait(1), row.animate.add(x).set_opacity(0.6))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert len(_draws(pld_ir, 15)) < len(_draws(pld_ir, 60))  # x is drawn from the pose on


def _two_chains(group, first, second):
    x, y = square(), square(at=(2.0, 0.0))
    x.node.key, y.node.key = "x", "y"
    row = PosedContainer(y)
    s = TL.Scene(fps=30)
    s.add(row)
    a = first(row, x, y)
    s.timeline = group(a, second(row, x, y))
    return s, a


def _add_x(row, x, y):
    return row.animate.add(x)


def _remove_y(row, x, y):
    return row.animate.remove(y)


@pytest.mark.parametrize("first", [_add_x, _remove_y], ids=["adopts", "releases"])
def test_a_chain_after_one_that_changes_a_containers_members_and_edits_them_is_refused(first) -> None:
    s, a = _two_chains(TL.Sequential, first, lambda row, x, y: row.animate.set_opacity(0.5))
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    msg = str(e.value)
    assert f"{a.site[0]}:{a.site[1]}" in msg and "the adopting chain" in msg and "directly" in msg


@pytest.mark.parametrize("group, first, second", [
    (TL.Parallel, _add_x, lambda row, x, y: row.animate.set_opacity(0.5)),  # one statement: Manim's old members
    (TL.Sequential, _add_x, lambda row, x, y: row.animate.shift(C.RIGHT)),  # the container's node carries them
    (TL.Sequential, _add_x, lambda row, x, y: x.animate.set_opacity(0.5)),  # the member addressed directly
    (TL.Sequential, lambda row, x, y: row.animate.set_opacity(0.5), _add_x),  # the edit comes first
], ids=["parallel", "placement", "direct", "edit-first"])
def test_a_chain_whose_targets_an_earlier_adoption_does_not_change_builds(group, first, second) -> None:
    s, _ = _two_chains(group, first, second)
    s.to_wire()


@pytest.mark.parametrize("call", [
    lambda row: row.animate.set_opacity(0.5),
    lambda row: row.animate.fade_to(RED, 0.5),
    lambda row: row.animate.set_color_by_gradient(RED, BLUE),
    lambda row: row.animate.set_submobject_colors_by_gradient(RED, BLUE),
    lambda row: row.animate.arrange(C.RIGHT),
], ids=["set_opacity", "fade_to", "gradient", "submobject_gradient", "arrange"])
@pytest.mark.parametrize("nested", [False, True], ids=["sequential", "parallel-branches"])
def test_an_edit_of_an_empty_containers_family_after_an_adoption_is_refused(call, nested) -> None:
    x = square()
    row = PosedContainer()
    s = TL.Scene(fps=30)
    s.add(row)
    a, b = row.animate.add(x), call(row)
    s.timeline = TL.Sequential(TL.Parallel(a), TL.Parallel(b)) if nested else TL.Sequential(a, b)
    with pytest.raises(NotImplementedError, match="the adopting chain"):
        s.to_wire()


@pytest.mark.parametrize("call", [
    lambda row: row.animate.set_opacity(0.5, family=False),
    lambda row: row.animate.shift(C.RIGHT).scale(2.0, about_point=C.ORIGIN),
    lambda row: row.animate.to_edge(C.LEFT),
], ids=["family=False", "shift-scale", "to_edge"])
def test_an_edit_of_the_container_alone_after_an_adoption_builds(call) -> None:
    x, y = square(), square(at=(2.0, 0.0))
    row = PosedContainer(y)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(x), call(row))
    s.to_wire()


def test_a_failed_compile_undoes_the_adoption() -> None:
    old, new = square(), square(at=(2.0, 0.0))
    box = StubContainer(old)  # its pose is not written: the compile fails after the hand-over
    s = TL.Scene(fps=30)
    s.add(box)
    s.timeline = TL.Sequential(box.animate.add(new))
    for _ in range(2):
        with pytest.raises(NotImplementedError, match="layout poses"):
            s.to_wire()
        assert box.submobjects == [old] and new.node.parent is None
    box.posed = True
    s.to_wire()
    assert box.submobjects == [old, new] and new.node.parent is box.node  # Manim's row holds it after the play


def test_a_turn_and_a_negative_scale_keep_the_sign() -> None:
    sq = square(at=(1.0, 0.0))
    pl = played([sq], sq.animate(rate_func=linear).rotate(0.5, about_point=C.ORIGIN).scale(-2, about_point=C.ORIGIN))
    local = pl.local[id(sq)]
    R = np.array([[math.cos(0.5), -math.sin(0.5), 0], [math.sin(0.5), math.cos(0.5), 0], [0, 0, 1.0]])
    np.testing.assert_allclose(pl.points(sq, 30)[:, :2], (-2 * (local @ R.T))[:, :2], atol=1e-12)


def test_a_stretch_of_a_node_another_animation_turns_is_refused() -> None:
    sq = square()
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Sequential(sq.animate.rotate(0.5), sq.animate.stretch(2, 0))
    with pytest.raises(NotImplementedError, match="shear"):
        s.to_wire()


def test_a_stretch_before_every_turn_in_a_sequential_is_kept() -> None:
    sq = square(at=(-0.5, -0.5))
    pl = played([sq], sq.animate(rate_func=linear).stretch(2, 0), sq.animate(rate_func=linear).rotate(0.5))
    local = pl.local[id(sq)]
    R = np.array([[math.cos(0.5), -math.sin(0.5), 0], [math.sin(0.5), math.cos(0.5), 0], [0, 0, 1.0]])
    np.testing.assert_allclose(pl.points(sq, 60)[:, :2], (local @ np.diag([2.0, 1, 1]) @ R.T)[:, :2], atol=1e-12)


@pytest.mark.parametrize("timeline", [
    lambda sq: TL.Sequential(TL.AnimationGroup(sq.animate.rotate(0.5)), TL.AnimationGroup(sq.animate.stretch(2, 0))),
    lambda sq: TL.AnimationGroup(sq.animate.rotate(0.5), sq.animate.stretch(2, 0)),
    lambda sq: TL.AnimationGroup(sq.animate.stretch(2, 0), sq.animate.rotate(0.5), lag_ratio=0.5),
    lambda sq: TL.LaggedStart(sq.animate.rotate(0.5), sq.animate.stretch(2, 0), lag_ratio=1),
    lambda sq: TL.Succession(sq.animate.rotate(0.5), sq.animate.stretch(2, 0), rate_func=smooth),
    lambda sq: TL.Parallel(sq.animate.stretch(2, 0), sq.animate.rotate(0.5).at(0.5)),
    lambda sq: TL.Sequential(TL.Parallel(sq.animate.stretch(2, 0), TL.Wait(1)), sq.animate.rotate(0.5),
                             sq.animate.stretch(3, 1)),
], ids=["groups in a Sequential", "a group", "an overlapping lagged group", "a lag-one group turning first",
        "a remapped Succession", "an overlap in a Parallel", "a stretch after the turn"])
def test_a_stretch_whose_order_before_the_turns_is_not_proved_is_refused(timeline) -> None:
    sq = square()
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = timeline(sq)
    with pytest.raises(NotImplementedError, match="shear"):
        s.to_wire()


@pytest.mark.parametrize("lag", [1, 1.5])
def test_a_stretch_before_the_turn_in_a_lag_one_group_is_kept_in_turn(lag, pld_ir, tmp_path) -> None:
    """Lag at least one: the members play in turn (a Succession), so the stretch is proved
    to come before the turn. The square is stretched alone up to the join, held through
    any gap, then turned stretched about its centre; Manim's group would end on the turn
    of the square as it stood at the group's start (its target is built before the
    stretch)."""
    from palladion.animation.tests.golden import Evaluated

    sq = square()
    sq.node.key = "sq"
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Sequential(TL.AnimationGroup(sq.animate(rate_func=linear).stretch(2, 0),
                                                 sq.animate(rate_func=linear).rotate(0.5), lag_ratio=lag),
                               TL.Wait(1 / 30))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    corners = np.array([[0, 0], [1, 0], [1, 1], [0, 1], [0, 0]], dtype=float)
    c = np.array([0.5, 0.5])

    def drawn(f):
        return ev.points("sq", f)[[0, 4, 8, 12, 15], :2]  # each line's start, then the last end

    def turned(w, angle):
        R = np.array([[math.cos(angle), -math.sin(angle)], [math.sin(angle), math.cos(angle)]])
        return c + ((corners - c) * [w, 1]) @ R.T

    join = int(lag * 30)
    for f, w, angle in [(15, 1.5, 0), (30, 2, 0), (join, 2, 0), (join + 15, 2, 0.25), (join + 30, 2, 0.5)]:
        np.testing.assert_allclose(drawn(f), turned(w, angle), atol=1e-9, err_msg=str(f))


def test_a_stretch_that_ends_before_the_turn_starts_in_a_parallel_is_the_sequentials(pld_ir, tmp_path) -> None:
    from palladion.animation.tests.golden import Evaluated

    def drawn(name, timeline):
        sq = square()
        sq.node.key = "sq"
        s = TL.Scene(fps=30)
        s.add(sq)
        s.timeline = timeline(sq.animate.stretch(2, 0), sq.animate.rotate(0.5))
        return Evaluated(pld_ir.exe, s, tmp_path, name=name)

    one = drawn("parallel", lambda a, b: TL.Parallel(a, b.at(1)))
    two = drawn("sequential", TL.Sequential)
    for f in (0, 15, 30, 45, 59):
        np.testing.assert_allclose(one.points("sq", f), two.points("sq", f), atol=1e-9, err_msg=str(f))


def test_a_stretch_before_the_turn_in_a_remapped_succession_is_kept() -> None:
    sq = square()
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Succession(sq.animate.stretch(2, 0), sq.animate.rotate(0.5), rate_func=smooth)
    s.to_wire()


# -- sizes read at the start, flips and fades under `.animate` (M3's coverage rows) -------------
def _box(pts):
    return pts.min(axis=0), pts.max(axis=0)


def test_animate_scale_to_fit_width_reads_the_width_at_the_start() -> None:
    sq, other = square(side=2.0, at=(1.0, 1.0)), square(side=1.0, at=(4.0, 0.0))
    pl = played([sq, other], sq.animate(rate_func=linear).scale(1.5),
                sq.animate(rate_func=linear).scale_to_fit_width(1.0),
                other.animate(rate_func=linear).match_height(sq)).watch(sq, other)
    lo, hi = _box(pl.points(sq, 60))
    assert hi[0] - lo[0] == pytest.approx(1.0) and hi[1] - lo[1] == pytest.approx(1.0)
    lo, hi = _box(pl.points(sq, 45))  # halfway from 3 to 1 wide, about the centre
    assert hi[0] - lo[0] == pytest.approx(2.0) and (lo + hi)[0] / 2 == pytest.approx(2.0)
    lo, hi = _box(pl.points(other, 90))
    assert hi[1] - lo[1] == pytest.approx(1.0)


def test_animate_stretch_to_fit_height_and_set_width() -> None:
    sq = square(side=2.0)
    pl = played([sq], sq.animate(rate_func=linear).stretch_to_fit_height(1.0),
                sq.animate(rate_func=linear).set_width(4.0)).watch(sq)
    lo, hi = _box(pl.points(sq, 30))
    assert (hi - lo)[:2] == pytest.approx([2.0, 1.0])
    lo, hi = _box(pl.points(sq, 60))
    assert (hi - lo)[:2] == pytest.approx([4.0, 2.0])  # set_width scales: the height follows


def test_animate_flip_moves_the_points_along_chords_as_manim_does() -> None:
    sq = M.VMobject().set_points_as_corners([[0, 0, 0], [2, 0, 0], [2, 1, 0], [0, 0, 0]])
    pl = played([sq], sq.animate(rate_func=linear).flip()).watch(sq)
    local = pl.local[id(sq)]
    c = (local.min(axis=0) + local.max(axis=0)) / 2
    mirrored = local.copy()
    mirrored[:, 0] = 2 * c[0] - local[:, 0]
    np.testing.assert_allclose(pl.points(sq, 30), mirrored, atol=1e-12)
    np.testing.assert_allclose(pl.points(sq, 15), (local + mirrored) / 2, atol=1e-12)  # chords: x squashed


def test_animate_fade_to_moves_the_colour_part_of_the_way() -> None:
    sq = square().set_fill(RED, opacity=1.0)
    pl = played([sq], sq.animate(rate_func=linear).fade_to(BLUE, 0.5)).watch(sq)
    want = 0.5 * (np.array(list(RED)) + np.array(list(BLUE)))
    np.testing.assert_allclose(pl.prop(sq, P.FillColor, 30), want, atol=1e-12)


def test_animate_become_raises_naming_its_form() -> None:
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match="MANIM_IDIOM.*morph"):
        square().animate.become(square())


def test_the_engine_draws_a_size_read_at_the_start(pld_ir) -> None:
    sq = square(side=2.0, at=(1.0, 1.0)).set_fill(RED, opacity=1.0).set_stroke(width=0)
    anims = [sq.animate(rate_func=linear).scale(1.5), sq.animate(rate_func=linear).scale_to_fit_width(1.0),
             sq.animate(rate_func=linear).flip()]
    s = TL.Scene(fps=30)
    s.add(sq)
    for k, a in enumerate(anims):
        a.key = f"a{k}"
    s.timeline = TL.Sequential(*anims)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, "a0", "a1", "a2").watch(sq)
    engine_agrees(pld_ir, pl, [sq], (15, 30, 45, 60, 75, 90))


# -- integration review (resized boxes, zero extents, fade_to's one colour, flips off the plane) ---
def test_a_resize_then_a_box_read_in_one_chain() -> None:
    sq, other = square(side=2.0, at=(1.0, 1.0)), square(side=1.0, at=(5.0, 0.0))
    pl = played([sq, other], sq.animate(rate_func=linear).scale_to_fit_width(3.0).next_to(other, C.UP),
                sq.animate(rate_func=linear).set_width(1.0).set_height(2.0)).watch(sq, other)
    lo, hi = _box(pl.points(sq, 30))
    olo, ohi = _box(pl.points(other, 30))
    assert (hi - lo)[0] == pytest.approx(3.0) and lo[1] == pytest.approx(ohi[1] + C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)
    lo, hi = _box(pl.points(sq, 60))
    assert (hi - lo)[:2] == pytest.approx([2.0, 2.0])  # set_height scales after set_width: 1 wide, then 2 high


def test_a_resize_by_a_negative_factor_keeps_its_box_ordered() -> None:
    sq, other = square(side=2.0), square(side=1.0, at=(5.0, 0.0))
    t = M.ValueTracker(-1.5)
    pl = played([sq, other, t], sq.animate(rate_func=linear).scale(t.value).next_to(other, C.UP)).watch(sq, other, t)
    lo, hi = _box(pl.points(sq, 30))
    olo, ohi = _box(pl.points(other, 30))
    assert (hi - lo)[0] == pytest.approx(3.0) and lo[1] == pytest.approx(ohi[1] + C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)


def test_a_zero_extent_is_left_as_it_is_as_in_manim() -> None:
    line = M.VMobject().set_points_as_corners([[0, 0, 0], [0, 2, 0]])
    pl = played([line], line.animate(rate_func=linear).scale_to_fit_width(2.0)).watch(line)
    np.testing.assert_allclose(pl.points(line, 30), pl.local[id(line)], atol=1e-12)


def test_a_zero_extent_left_by_an_earlier_clip_is_left_as_it_is() -> None:
    sq = square(side=2.0)
    pl = played([sq], sq.animate(rate_func=linear).stretch(0.0, 0),
                sq.animate(rate_func=linear).scale_to_fit_width(2.0)).watch(sq)
    assert np.all(np.isfinite(pl.points(sq, 60)))
    lo, hi = _box(pl.points(sq, 60))
    assert (hi - lo)[:2] == pytest.approx([0.0, 2.0])


@pytest.mark.parametrize("fill_opacity", [1.0, 0.0])
def test_fade_to_blends_the_one_colour_manim_reads(fill_opacity) -> None:
    sq = square().set_fill(RED, opacity=fill_opacity).set_stroke(BLUE, width=4)
    pl = played([sq], sq.animate(rate_func=linear).fade_to(GREEN, 0.5)).watch(sq)
    base = np.array(list(RED if fill_opacity else BLUE))
    want = 0.5 * (base + np.array(list(GREEN)))
    np.testing.assert_allclose(pl.prop(sq, P.FillColor, 30), want, atol=1e-12)
    np.testing.assert_allclose(pl.prop(sq, P.StrokeColor, 30), want, atol=1e-12)


def test_fade_to_reads_an_earlier_colour_of_the_chain() -> None:
    sq = square().set_fill(RED, opacity=1.0).set_stroke(BLUE, width=4)
    pl = played([sq], sq.animate(rate_func=linear).set_fill(WHITE).fade_to(GREEN, 0.5)).watch(sq)
    want = 0.5 * (np.array(list(WHITE)) + np.array(list(GREEN)))
    np.testing.assert_allclose(pl.prop(sq, P.StrokeColor, 30), want, atol=1e-12)


def test_a_flip_about_a_pivot_off_the_plane_reflects_z_along_chords() -> None:
    sq = square(side=2.0, at=(1.0, 0.0))
    pl = played([sq], sq.animate(rate_func=linear).flip(C.UP, about_point=(0.0, 0.0, 2.0))).watch(sq)
    start = pl.points(sq, 0)
    for frame, p in ((15, 0.5), (30, 1.0)):  # Manim: each point moves along its chord to its mirror image
        mirror = start * [-1, 1, -1] + [0.0, 0.0, 4.0]
        np.testing.assert_allclose(pl.points(sq, frame), start + p * (mirror - start), atol=1e-9)


def test_fade_to_reads_an_earlier_transparency_of_the_chain() -> None:
    sq = square().set_fill(RED, opacity=1.0).set_stroke(BLUE, width=4)
    pl = played([sq], sq.animate(rate_func=linear).set_fill(opacity=0.0).fade_to(GREEN, 0.5)).watch(sq)
    want = 0.5 * (np.array(list(BLUE)) + np.array(list(GREEN)))
    np.testing.assert_allclose(pl.prop(sq, P.FillColor, 30), want, atol=1e-12)


def _colours(pld_ir, frame: int) -> list:
    import struct

    return [[struct.unpack(">f", bytes.fromhex(d["paint"]["value"]["color"][k].removeprefix("f32:")))[0] for k in "xyz"]
            for d in _draws(pld_ir, frame)]


def test_the_engine_draws_resized_boxes_zero_extents_and_one_faded_colour(pld_ir) -> None:
    sq, other = square(side=2.0, at=(1.0, 1.0)), square(side=1.0, at=(5.0, 0.0))
    line = M.VMobject().set_points_as_corners([[-3, -2, 0], [-3, 0, 0]])
    t = M.ValueTracker(-1.5)
    anims = [sq.animate(rate_func=linear).scale_to_fit_width(3.0).next_to(other, C.UP),
             sq.animate(rate_func=linear).scale(t.value).next_to(other, C.DOWN),
             sq.animate(rate_func=linear).stretch(0.0, 0),
             sq.animate(rate_func=linear).scale_to_fit_width(2.0),
             line.animate(rate_func=linear).scale_to_fit_width(2.0)]
    s = TL.Scene(fps=30)
    s.add(sq, other, line, t)
    for k, a in enumerate(anims):
        a.key = f"a{k}"
    s.timeline = TL.Sequential(*anims)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, *(f"a{k}" for k in range(5))).watch(sq, other, line, t)
    engine_agrees(pld_ir, pl, [sq, other, line], (15, 30, 45, 60, 75, 90, 105, 120, 135, 150))


@pytest.mark.parametrize("fill_opacity", [1.0, 0.0])
def test_the_engine_draws_fade_to_with_one_colour(pld_ir, fill_opacity) -> None:
    sq = square().set_fill(RED, opacity=fill_opacity).set_stroke(BLUE, width=4)
    a = sq.animate(rate_func=linear).fade_to(GREEN, 0.5)
    a.key = "a0"
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = a
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, "a0").watch(sq)
    for frame in (15, 30):  # each paint moves from its own colour to the one blend, which both end on
        fill, stroke = (np.array(pl.prop(sq, p, frame)) for p in (P.FillColor, P.StrokeColor))
        drawn = _colours(pld_ir, frame)
        assert any(np.allclose(c, stroke, atol=2e-6) for c in drawn), frame
        for c in drawn:
            assert np.allclose(c, fill, atol=2e-6) or np.allclose(c, stroke, atol=2e-6), (frame, c)
    np.testing.assert_allclose(fill, stroke, atol=1e-12)


# -- review-code high (8cd651a5) ------------------------------------------------------------------
class _Widget(M.VGroup):
    def __init__(self, icon, frame):
        super().__init__(icon, frame)
        self.icon = icon

    def move_icon(self):
        self.icon.shift(C.RIGHT)
        return self


def test_a_named_child_handle_is_the_chains_view_not_the_real_member() -> None:
    icon, box = square(), square(side=3.0)
    w = _Widget(icon, box)
    before = np.array(icon.points)
    pl = played([icon, box], TL.Wait(1), w.animate(rate_func=linear).move_icon()).watch(icon, box)
    np.testing.assert_array_equal(icon.points, before)  # writing the builder moves nothing
    np.testing.assert_allclose(pl.points(icon, 30), pl.local[id(icon)], atol=1e-12)
    np.testing.assert_allclose(pl.points(icon, 60), pl.local[id(icon)] + C.RIGHT, atol=1e-12)


def test_a_keyed_member_is_reached_through_the_view() -> None:
    a = square()
    d = M.VDict({"a": a})
    assert d.live["a"] is not a and d.live["a"]._real is a


class _Remove(TL.Animation):
    def removes(self):
        return list(self.mobjects)


def test_removing_an_owner_removes_its_members_too() -> None:
    from palladion.animation import FadeIn

    a, b = square(), square(at=(2.0, 0.0))
    a.node.key, b.node.key = "a", "b"
    w = M.InWorld(a, b)
    s = TL.Scene(fps=30)
    s.add(w)
    s.timeline = TL.Sequential(_Remove(w), TL.Wait(1), FadeIn(a))
    model = Model(s.to_wire())
    assert [c.end for c in model.clips(model.node("b"), P.Visible)] == [(0.0,)]  # b stays off with its owner
    assert [c.end for c in model.clips(model.node("a"), P.Visible)] == [(0.0,), (1.0,)]


def test_an_owners_animation_suspends_its_members_followed_properties() -> None:
    t = M.ValueTracker(0.3, key="t")
    a = square()
    a.node.key = "a"
    a.node.fill_opacity = t.value
    w = M.InWorld(a)
    s = TL.Scene(fps=30)
    s.add(w, t)
    s.timeline = TL.Sequential(w.animate.set_fill(opacity=0.5), t.animate.set_value(0.9))
    model = Model(s.to_wire())
    clips = model.clips(model.node("a"), P.FillOpacity)
    assert clips and all(c.release for c in clips)  # the member resumes its tracker after the edit


def test_a_read_of_a_tracker_on_another_scene_is_refused() -> None:
    t = M.ValueTracker(1.0, key="t")
    a, b = square(), square()
    s1 = TL.Scene(fps=30)
    s1.add(a, t)
    b.shift(C.RIGHT * t.get_value())
    s2 = TL.Scene(fps=30)
    s2.add(b)
    with pytest.raises(ValueError, match="another scene"):
        s2.to_wire()
    assert t.node.parent is s1.root


def test_animate_set_visible_is_refused_before_it_writes_the_node() -> None:
    sq = square()
    base = sq.node.visible
    with pytest.raises(NotImplementedError, match="FadeOut"):
        sq.animate.set(visible=False)
    assert sq.node.visible == base and sq.visible is True


def test_a_members_box_read_after_its_owners_move_in_the_chain_is_where_the_move_left_it() -> None:
    from .test_animate_members import Run

    a, b = square(), square(at=(2.0, 0.0))
    w = M.InWorld(a, b)
    s = TL.Scene(fps=30)
    s.add(w)
    s.timeline = w.animate(rate_func=linear, key="move").shift(C.RIGHT).next_to(
        C.ORIGIN, C.RIGHT, buff=0, index_of_submobject_to_align=0)
    r = Run(s, [w, a, b], ["move"])
    np.testing.assert_allclose(r.points(a, 30), r.points(a, 0) + np.array([0.0, -0.5, 0.0]), atol=1e-12)


def test_a_members_box_read_after_its_owners_size_in_the_chain_is_refused() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    w = M.InWorld(a, b)
    with pytest.raises(NotImplementedError, match="owner"):
        w.animate.scale(2).next_to(C.ORIGIN, C.RIGHT, buff=0, index_of_submobject_to_align=0)


def test_a_stagger_over_a_rigid_owners_members_is_refused() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    w = M.InWorld(a, b)
    s = TL.Scene(fps=30)
    s.add(w)
    s.timeline = w.animate(rate_func=linear, lag_ratio=0.5).shift(C.RIGHT)
    with pytest.raises(NotImplementedError, match="lag_ratio"):
        s.to_wire()


def test_adoptions_are_applied_in_the_authored_order() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    row = PosedContainer()
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.add(a), row.animate.add(b))
    s.to_wire()
    assert row.submobjects == [a, b] and row.node.children == [a.node, b.node]


def test_the_last_membership_call_of_a_layout_chain_wins() -> None:
    x, y = square(), square(at=(2.0, 0.0))
    x.node.key = "x"
    row = PosedContainer(x, y)
    s = TL.Scene(fps=30)
    s.add(row)
    anim = row.animate.remove(x).add(x)
    assert anim.removes() == [] and anim.introduces_at_end() == [(x, None)]
    model = Model((setattr(s, "timeline", anim), s.to_wire())[1])
    assert all(c.end != (0.0,) for c in model.clips(model.node("x"), P.Visible))


def test_a_released_member_stays_out_of_a_later_introduction_of_its_container() -> None:
    from palladion.animation import FadeIn

    x, y = square(), square(at=(2.0, 0.0))
    y.node.key = "y"
    row = PosedContainer(x, y)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.remove(y), _Remove(row), TL.Wait(1), FadeIn(row))
    model = Model(s.to_wire())
    assert model.clips(model.node("y"), P.Visible)[-1].end == (0.0,)
    x, y = square(), square(at=(2.0, 0.0))  # the container brought on by the fade alone
    y.node.key = "y"
    row = PosedContainer(x, y)
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(row.animate.remove(y), TL.Wait(1), FadeIn(row))
    model = Model(s.to_wire())
    assert all(c.end == (0.0,) for c in model.clips(model.node("y"), P.Visible))


def test_a_copied_builder_records_its_own_edits() -> None:
    sq = square()
    a = sq.animate(rate_func=linear).shift(C.RIGHT)
    b = a.copy().shift(C.UP)
    pl = played([sq], a, b).watch(sq)
    np.testing.assert_allclose(pl.points(sq, 30), pl.local[id(sq)] + C.RIGHT, atol=1e-12)
    np.testing.assert_allclose(pl.points(sq, 60), pl.local[id(sq)] + 2 * C.RIGHT + C.UP, atol=1e-12)


class _AtEnd(TL.Animation):
    def introduces_at_end(self):
        return [(m, None) for m in self.mobjects]


def test_an_animation_groups_members_clean_up_in_their_order() -> None:
    x = square()
    x.node.key = "x"
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.AnimationGroup(_Remove(x), _AtEnd(x))
    model = Model(s.to_wire())
    assert all(c.end == (1.0,) for c in model.clips(model.node("x"), P.Visible))  # Manim: removed, then back


def test_an_animation_groups_explicit_group_does_not_imply_a_hold() -> None:
    t = M.ValueTracker(0.3, key="t")
    a, b = square(), square(at=(2.0, 0.0))
    a.node.key = "a"
    a.node.fill_opacity = t.value
    s = TL.Scene(fps=30)
    s.add(a, b, t)
    s.timeline = TL.AnimationGroup(b.animate.shift(C.RIGHT), t.animate.set_value(0.2), group=M.VGroup(a, b))
    model = Model(s.to_wire())
    clips = model.clips(model.node("a"), P.FillOpacity)
    assert not clips  # group= alone does not hold any of its members


def test_an_animation_groups_group_holds_what_each_member_names_for_it() -> None:
    # Manim's group holds each member's `mobject`, which for TransformFromCopy is the
    # target, not the source it names first: a source following a tracker keeps following
    # it while the group plays.
    class FromCopy(TL.Animation):
        def __init__(self, source, target, **kw):
            super().__init__(source, **kw)
            self.target = target

        def _grouped_mobjects(self) -> list:
            return [self.target]

        def _suspends_nodes(self):
            return [self.target.node]

    t = M.ValueTracker(0.3, key="t")
    a, b = square(), square(at=(2.0, 0.0))
    a.node.key = "a"
    a.node.fill_opacity = t.value
    s = TL.Scene(fps=30)
    s.add(a, b, t)
    s.timeline = TL.AnimationGroup(FromCopy(a, b), t.animate.set_value(0.2))
    model = Model(s.to_wire())
    assert model.clips(model.node("a"), P.FillOpacity) == []  # it follows t throughout: nothing holds it


def test_an_elastic_succession_is_refused() -> None:
    a = square()
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(TL.Succession(a.animate.shift(C.RIGHT), run_time=(1, 3)).until(3.0))
    with pytest.raises(NotImplementedError, match="elastic"):
        s.to_wire()


@pytest.mark.parametrize("factor", ["constant", "tracker"])
def test_animate_scale_forwards_scale_stroke(factor) -> None:
    sq = square().set_stroke(BLUE, width=4)
    t = M.ValueTracker(2.0)
    k = 2.0 if factor == "constant" else t.get_value()
    pl = played([sq, t], sq.animate(rate_func=linear).scale(k, scale_stroke=True)).watch(sq, t)
    w0, w15, w30 = (pl.prop(sq, P.StrokeWidth, f)[0] for f in (0, 15, 30))
    assert (w15 / w0, w30 / w0) == pytest.approx((1.5, 2.0))


def test_a_scale_of_the_strokes_counts_as_an_edit_of_the_family() -> None:
    assert square().animate.scale(2.0, scale_stroke=True)._edits_family
    assert not square().animate.scale(2.0)._edits_family
    with pytest.raises(TypeError, match="scale_stroke"):
        PosedContainer().animate.scale(2.0, scale_stroke=True)  # not a vector handle, as in Manim


# -- review-code high, second round (3df0d125) ----------------------------------------------------
def test_chained_stroke_scales_keep_the_widths_units() -> None:
    sq = square().set_stroke(BLUE, width=4)
    pl = played([sq], sq.animate(rate_func=linear).scale(2.0, scale_stroke=True).scale(2.0, scale_stroke=True))
    w0, w30 = (pl.prop(sq, P.StrokeWidth, f)[0] for f in (0, 30))
    assert w30 / w0 == pytest.approx(4.0)


def test_a_copied_builder_copies_what_was_recorded_not_the_arguments_later_values() -> None:
    sq = square()
    v = np.array([1.0, 0.0, 0.0])
    a = sq.animate(rate_func=linear).shift(v)
    v[:] = [0.0, 1.0, 0.0]
    b = a.copy()
    pl = played([sq], a, b).watch(sq)
    np.testing.assert_allclose(pl.points(sq, 60), pl.local[id(sq)] + 2 * C.RIGHT, atol=1e-12)


class _PrivateWidget(M.VGroup):
    def __init__(self, icon, frame):
        super().__init__(icon, frame)
        self._icon = icon
        self.rows = [[icon], {"frame": frame}]

    def move_private(self):
        self._icon.shift(C.RIGHT)
        return self

    def move_nested(self):
        self.rows[0][0].shift(C.UP)
        self.rows[1]["frame"].shift(C.UP)
        return self


@pytest.mark.parametrize("method, moved, by", [("move_private", "icon", C.RIGHT), ("move_nested", "both", C.UP)])
def test_private_and_nested_member_references_are_the_chains_views(method, moved, by) -> None:
    icon, box = square(), square(side=3.0)
    w = _PrivateWidget(icon, box)
    before = np.array(icon.points), np.array(box.points)
    pl = played([icon, box], getattr(w.animate(rate_func=linear), method)()).watch(icon, box)
    np.testing.assert_array_equal(icon.points, before[0])
    np.testing.assert_array_equal(box.points, before[1])
    np.testing.assert_allclose(pl.points(icon, 30), pl.local[id(icon)] + by, atol=1e-12)
    np.testing.assert_allclose(pl.points(box, 30), pl.local[id(box)] + (by if moved == "both" else 0), atol=1e-12)


def test_an_explicit_group_on_another_scene_is_refused_before_anything_is_written() -> None:
    t = M.ValueTracker(0.3, key="t")
    a, b = square(), square(at=(2.0, 0.0))
    a.node.key = "a"
    a.node.fill_opacity = t.value
    s1, s2 = TL.Scene(fps=30), TL.Scene(fps=30)
    s1.add(a, t)
    s2.add(b)
    s2.timeline = TL.AnimationGroup(b.animate.shift(C.RIGHT), group=M.VGroup(a, b))
    with pytest.raises(ValueError, match="another scene"):
        s2.to_wire()
    model = Model(s1.to_wire())
    assert model.clips(model.node("a"), P.FillOpacity) == []


def test_repeated_compiles_of_an_explicit_group_write_the_same_clips() -> None:
    t = M.ValueTracker(0.3, key="t")
    a, b = square(), square(at=(2.0, 0.0))
    a.node.key = "a"
    a.node.fill_opacity = t.value
    s = TL.Scene(fps=30)
    s.add(a, b, t)
    s.timeline = TL.AnimationGroup(b.animate.shift(C.RIGHT), t.animate.set_value(0.2), group=M.VGroup(a, b),
                                   suspend_mobject_updating=True)
    first, second = (Model(s.to_wire()) for _ in range(2))
    assert len(first.clips(first.node("a"), P.FillOpacity)) == len(second.clips(second.node("a"), P.FillOpacity)) == 1


def test_an_explicit_group_adds_to_the_members_own_suspension() -> None:
    t = M.ValueTracker(0.3, key="t")
    a, b = square(), square(at=(2.0, 0.0))
    a.node.key = "a"
    a.node.fill_opacity = t.value
    s = TL.Scene(fps=30)
    s.add(a, b, t)
    s.timeline = TL.AnimationGroup(a.animate.set_fill(opacity=0.5), group=M.VGroup(b))
    model = Model(s.to_wire())
    clips = model.clips(model.node("a"), P.FillOpacity)
    assert clips and all(c.release for c in clips)


def test_a_group_adding_its_own_placement_keeps_its_members_cleanup_order() -> None:
    class _Front(TL.AnimationGroup):
        def places(self):
            return [(m, "front") for m in self.animations[0].mobjects]

    x = square()
    x.node.key = "x"
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = _Front(_Remove(x), _AtEnd(x))
    model = Model(s.to_wire())
    assert all(c.end == (1.0,) for c in model.clips(model.node("x"), P.Visible))


def test_a_paint_lag_over_an_owner_counts_its_drawn_members_only() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    for m in (a, b):
        m.set_fill(RED, opacity=0.0)
    w = M.InWorld(a, b)
    pl = played([w], w.animate(rate_func=linear, lag_ratio=0.5).set_fill(opacity=1.0)).watch(a, b)
    assert (pl.prop(a, P.FillOpacity, 15)[0], pl.prop(b, P.FillOpacity, 15)[0]) == pytest.approx((0.75, 0.25))


def test_a_box_read_of_a_member_adopted_in_the_chain_after_the_owners_move_is_refused() -> None:
    a, x = square(), square(at=(2.0, 0.0))
    row = LayoutStub(a)
    with pytest.raises(NotImplementedError, match="owner"):
        row.animate.add(x).shift(C.RIGHT).next_to(C.ORIGIN, C.RIGHT, buff=0, index_of_submobject_to_align=1)


def test_a_nested_release_is_scoped_to_its_membership_edge() -> None:
    from palladion.animation import FadeIn

    x = square()
    x.node.key = "x"
    inner = PosedContainer(x)
    outer = PosedContainer(inner)
    s = TL.Scene(fps=30)
    s.add(outer)
    s.timeline = TL.Sequential(outer.animate.remove(inner), TL.Wait(1), FadeIn(inner))
    model = Model(s.to_wire())
    clips = model.clips(model.node("x"), P.Visible)
    assert not clips or clips[-1].end == (1.0,)  # back with the owner it never left


def test_a_release_ordered_against_an_introduction_by_its_time_is_the_sequentials() -> None:
    from palladion.animation import FadeIn

    def shown(at):
        a, b = square(), square(at=(2.0, 0.0))
        a.node.key, b.node.key = "a", "b"
        row = PosedContainer(a, b)
        s = TL.Scene(fps=30)
        s.add(row)
        release, back = row.animate.remove(b), FadeIn(row)
        s.timeline = TL.Sequential(release, back) if at is None else TL.Parallel(release.at(0.0), back.at(at))
        model = Model(s.to_wire())
        return [[(c.start, c.end) for c in model.clips(model.node(k), P.Visible)] for k in "ab"]

    assert shown(1.0) == shown(None) and shown(1.0)[1]  # b is out, and the row comes on without it
    with pytest.raises(NotImplementedError, match="Sequential"):
        shown(0.5)  # they overlap


# -- final verification (215a7f7e) ----------------------------------------------------------------
def test_a_box_read_does_not_search_every_view(monkeypatch) -> None:
    from palladion.mobject import animate as A

    scans = []
    real_init = A._Views.__init__

    class Counting(dict):
        def values(self):
            scans.append(1)
            return super().values()

    def init(self, *args, **kwargs):
        real_init(self, *args, **kwargs)
        self.views = Counting()

    monkeypatch.setattr(A._Views, "__init__", init)
    M.VGroup(*(square(at=(i, 0.0)) for i in range(40))).animate.center()
    assert len(scans) < 5  # not once per member


def test_a_keyed_member_in_a_dict_subclass_is_the_chains_view() -> None:
    from collections import OrderedDict

    class Named(M.VGroup):
        def __init__(self, icon):
            super().__init__(icon)
            self.named = OrderedDict(icon=icon)

        def move_named(self):
            self.named["icon"].shift(C.RIGHT)
            return self

    icon = square()
    w = Named(icon)
    before = np.array(icon.points)
    pl = played([icon], w.animate(rate_func=linear).move_named()).watch(icon)
    np.testing.assert_array_equal(icon.points, before)
    np.testing.assert_allclose(pl.points(icon, 30), pl.local[id(icon)] + C.RIGHT, atol=1e-12)


def test_a_container_that_cannot_be_rebuilt_holding_members_is_refused() -> None:
    from collections.abc import Sequence

    class Frozen(Sequence):
        def __init__(self, *items):
            self._items = items

        def __getitem__(self, i):
            return self._items[i]

        def __len__(self):
            return len(self._items)

    class Holder(M.VGroup):
        def __init__(self, icon):
            super().__init__(icon)
            self.items = Frozen(icon)

        def move_first(self):
            self.items[0].shift(C.RIGHT)
            return self

    icon = square()
    h = Holder(icon)
    before = np.array(icon.points)
    with pytest.raises(NotImplementedError, match="Frozen"):
        h.animate.move_first()
    np.testing.assert_array_equal(icon.points, before)


def test_a_view_binds_its_own_member_list_after_the_handle_bound_its() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    g = M.VGroup(a, b)
    assert len(g.submobjects) == 2  # the group's bound list, made now
    members = g.live.submobjects
    assert [m._real for m in members] == [a, b] and all(m is not h for m, h in zip(members, (a, b), strict=True))
    with pytest.raises(TypeError, match="live"):
        members.append(square())  # a view's list is the view's: its edits are refused as the view's
    anim = g.animate.fade_to(RED, 0.5)
    assert {(id(c.node), c.prop) for c in anim.changes()} >= {(id(a.node), "fill_color"), (id(b.node), "fill_color")}
    assert g.submobjects == [a, b]


def test_a_surfaces_fill_is_animated_on_its_material() -> None:
    from palladion.three_d import ParametricSurface
    from palladion.theme.colors import srgb_to_linear

    s = ParametricSurface(lambda u, v: (u, v, 0))
    s.set_fill(opacity=0.6)
    targets = {c.prop: c.tween[1] for c in s.animate.set_fill(RED, opacity=0.2).changes()}
    assert targets == {"base_color": pytest.approx(srgb_to_linear(RED)), "opacity": 0.2}
    assert repr(s.live.get_fill_opacity()) == repr(s.node.read("opacity", 0))  # the node's, not the style's
    blend = {c.prop: c.tween[1] for c in s.animate.set_color(BLUE).fade_to(RED, 0.5).changes()}
    assert set(blend) == {"base_color"}
    with pytest.raises(NotImplementedError, match="colour"):
        s.animate.fade_to(RED, 0.5)  # its colour at the start is a linear read: refused, not left out
    with pytest.raises(NotImplementedError, match="mesh lines"):
        s.animate.set_stroke(width=2)


def test_a_wrapped_node_without_paint_refuses_an_animated_paint() -> None:
    from palladion.core import Group as CoreGroup

    w = M.Mobject(CoreGroup())
    with pytest.raises(NotImplementedError, match="paint the shapes"):
        w.set_fill(RED)
    with pytest.raises(NotImplementedError, match="paint the shapes"):
        w.animate.set_fill(RED)


def test_a_views_z_index_is_the_nodes() -> None:
    s = square()
    s.z_index = 7
    assert s.z_index == 7 and s.live.z_index == 7 and s.animate._views.view(s).z_index == 7
    g = M.VGroup(s)
    g.z_index = 3  # a collection has no node: its own
    assert g.live.z_index == 3


def test_a_surfaces_fade_reads_a_fill_cleared_before_the_chain_as_the_static_call() -> None:
    """`set_fill(BLUE)` sets the colour alone: the fill is still clear when `fade_to` runs,
    so it blends from the stroke, as the static call does."""
    from palladion.three_d import ParametricSurface

    def chain(m):
        return m.shift(C.RIGHT).set_fill(BLUE).fade_to(RED, 0.5).set_opacity(1)

    static = ParametricSurface(lambda u, v: (u, v, 0)).set_fill(opacity=0).set_stroke(WHITE, width=0)
    chain(static)
    s = ParametricSurface(lambda u, v: (u, v, 0)).set_fill(opacity=0).set_stroke(WHITE, width=0)
    got = {c.prop: c.tween[1] for c in chain(s.animate).changes() if c.tween is not None}
    assert np.allclose(got["base_color"], static.node.base_color)


def test_a_surfaces_fade_from_a_fill_opacity_that_varies_is_refused() -> None:
    from palladion import expr as X
    from palladion.three_d import ParametricSurface

    s = ParametricSurface(lambda u, v: (u, v, 0)).set_fill(opacity=1 + 0 * X.time())
    with pytest.raises(NotImplementedError, match="fill opacity is not a number"):
        s.animate.set_fill(BLUE).fade_to(RED, 0.5)


def test_a_surfaces_fade_from_a_clear_fill_blends_from_its_stroke_as_the_static_call() -> None:
    from palladion.three_d import ParametricSurface

    def chain(m):
        return m.set_fill(BLUE, opacity=0).set_stroke(WHITE, width=0).fade_to(RED, 0.5).set_opacity(1)

    static = chain(ParametricSurface(lambda u, v: (u, v, 0)))
    s = ParametricSurface(lambda u, v: (u, v, 0))
    got = {c.prop: c.tween[1] for c in chain(s.animate).changes()}
    assert np.allclose(got["base_color"], static.node.base_color)


@pytest.mark.parametrize("base_opacity", [0.0, 0.6])
def test_a_surfaces_fade_chooses_by_its_fill_opacity_at_the_start_when_the_chain_sets_none(base_opacity) -> None:
    from palladion.three_d import ParametricSurface

    def chain(m):
        return m.set_fill(color=BLUE).fade_to(RED, 0.5)

    def made():
        return ParametricSurface(lambda u, v: (u, v, 0)).set_fill(opacity=base_opacity).set_stroke(WHITE, width=0)

    static = chain(made())  # a clear fill blends from the stroke's colour (white), as Manim's get_color reads
    s = made()
    got = {c.prop: c.tween[1] for c in chain(s.animate).changes()}
    assert np.allclose(got["base_color"], static.node.base_color)


def test_a_surfaces_fade_refuses_a_fill_opacity_that_varies() -> None:
    from palladion import expr as X
    from palladion.three_d import ParametricSurface

    s = ParametricSurface(lambda u, v: (u, v, 0))
    s.node.opacity = X.time() * 0.5
    with pytest.raises(NotImplementedError, match="opacity"):
        s.animate.set_fill(color=BLUE).fade_to(RED, 0.5)


# -- a line's ends (V5: `put_start_and_end_on`, `Line.set_angle`; goldens in animation/tests) ------------
def _line(a=(-1.0, 0.0, 0.0), b=(1.0, 0.5, 0.0)) -> M.VMobject:
    return M.VMobject().set_points_as_corners([a, b])


@pytest.mark.parametrize("write, match", [
    (lambda ln: ln.animate.shift(C.UP).put_start_and_end_on(C.LEFT, C.RIGHT), "after another move"),
    (lambda ln: ln.animate.put_start_and_end_on(C.LEFT, C.RIGHT).shift(C.UP), "after `put_start_and_end_on`"),
    (lambda ln: ln.animate.put_start_and_end_on(C.LEFT, C.RIGHT).scale(2), "after `put_start_and_end_on`"),
    (lambda ln: ln.animate.put_start_and_end_on(C.LEFT, C.RIGHT).next_to(square(), C.UP),
     "after `put_start_and_end_on`"),
    (lambda ln: ln.animate.put_start_and_end_on(C.LEFT, (1.0, 0.0, 1.0)), "different depths"),
    (lambda ln: _line((1.0, 1.0, 0.0), (1.0, 1.0, 0.0)).animate.put_start_and_end_on(C.LEFT, C.RIGHT), "coincide"),
    (lambda ln: _line((0.0, 0.0, 0.0), (1.0, 0.0, 1.0)).animate.put_start_and_end_on(C.LEFT, C.RIGHT),
     "not at one depth"),
], ids=["after a move", "a move after", "a scale after", "a placement after", "ends at two depths",
        "a line of no length", "a line out of the plane"])
def test_a_lines_ends_that_a_similarity_cannot_carry_are_refused_at_the_authors_line(write, match) -> None:
    with pytest.raises(NotImplementedError, match=match):
        write(_line())


def test_set_angle_is_a_lines_method_under_animate_too() -> None:
    with pytest.raises(AttributeError, match="set_angle"):
        square().animate.set_angle(1.0)


def test_a_lines_ends_are_read_as_they_are_when_the_animation_starts() -> None:
    from palladion import expr as X

    ln = _line()
    view = ln.animate._views.view(ln)
    start, end = view._captured_ends()
    assert all(isinstance(c, X.Expr) for c in (*start[:2], *end[:2]))  # captured world reads, not the base


@pytest.mark.parametrize("read", ["get_start", "get_end", "get_all_points", "get_points_defining_boundary",
                                  "get_center_of_mass", "get_anchors"])
def test_only_put_start_and_end_on_reads_the_ends_every_other_read_of_the_points_refuses(read) -> None:
    ln = _line()
    with pytest.raises(NotImplementedError, match="reads the points|control points"):
        getattr(ln.animate._views.view(ln), read)()


def _geometry_line(*args, **kwargs):
    from palladion.geometry import Line

    return Line(*args, **kwargs)


@pytest.mark.parametrize("write", [lambda ln: ln.live.put_start_and_end_on(C.LEFT, C.RIGHT),
                                   lambda ln: _geometry_line().live.set_angle(1.0)],
                         ids=["put_start_and_end_on", "set_angle"])
def test_a_live_view_refuses_the_ends_as_its_other_edits(write) -> None:
    with pytest.raises(TypeError, match="live"):
        write(_line())


def test_an_arrow_refuses_put_start_and_end_on_its_scale_keeps_its_tips() -> None:
    """Manim's `put_start_and_end_on` scales the subject with its own `scale`, and
    `Arrow.scale` keeps its tips' size and resets its stroke width from its length, so
    the target is not one similarity of the family, which the ends form carries: its
    `scale` is an override without the plain map's mark, refused. (`set_angle` turns the
    family with `rotate`, the plain map, and is Manim's for an arrow: golden
    `v5_animate`.)"""
    from palladion.geometry import Arrow

    with pytest.raises(NotImplementedError, match="Arrow.scale. is not the plain map"):
        Arrow(C.LEFT, C.RIGHT + C.UP).animate.put_start_and_end_on(C.LEFT, C.RIGHT)


def _line_scaling(how: str):
    """A `Line` whose own `scale` does more than map its points (`how`)."""
    from palladion.geometry import Line

    class Scaling(Line):
        def scale(self, scale_factor, *args, **kwargs):
            if how == "squared":
                return super().scale(scale_factor * scale_factor, *args, **kwargs)
            super().scale(scale_factor, *args, **kwargs)
            if how == "stroke" or scale_factor > 1:  # "enlarged": the stroke only when it grows
                self.set_stroke(width=8)
            return self

    return Scaling(C.LEFT, C.RIGHT + C.UP)


def _arrow():
    from palladion.geometry import Arrow

    return Arrow(C.LEFT, C.RIGHT)


@pytest.mark.parametrize("make, plain", [
    (lambda: _geometry_line(), True),
    (lambda: _geometry_line(C.LEFT, C.RIGHT, path_arc=1.0), True),
    (lambda: M.VGroup(_line(), square()), True),
    (lambda: _line_scaling("stroke"), False),
    (lambda: _line_scaling("enlarged"), False),
    (lambda: _line_scaling("squared"), False),
    (lambda: _arrow(), False),
], ids=["a line", "an arced line", "a collection", "a scale that sets the stroke too",
        "a scale that sets the stroke when it enlarges", "a scale by another factor", "an arrow"])
def test_a_handles_own_scale_is_the_plain_map_only_where_the_kernels_marked_one_is_its_own(make, plain) -> None:
    from palladion.mobject.animate import scales_plainly

    assert scales_plainly(make()) is plain


@pytest.mark.parametrize("how", ["stroke", "enlarged"])
def test_a_line_whose_own_scale_also_sets_its_stroke_refuses_put_start_and_end_on(how) -> None:
    with pytest.raises(NotImplementedError, match="not the plain map.*ReplacementTransform"):
        _line_scaling(how).animate.put_start_and_end_on(C.LEFT, C.RIGHT)


def test_a_line_and_an_arced_line_take_put_start_and_end_on() -> None:
    for ln in (_geometry_line(C.LEFT, C.RIGHT), _geometry_line(C.LEFT, C.RIGHT, path_arc=1.0)):
        ln.animate.put_start_and_end_on(C.DOWN, C.UP)


def test_a_lines_ends_inside_an_owner_are_refused_until_its_owners_frame_is_taken() -> None:
    from palladion.core import Group as CoreGroup

    ln = _geometry_line(C.LEFT, C.RIGHT)
    owner = M.Owner(CoreGroup(), ln)
    owner.node.translation = (0.5, 0.0, 0.0)
    s = TL.Scene(fps=30)
    s.add(owner)
    s.timeline = TL.Sequential(ln.animate.put_start_and_end_on(C.DOWN, C.UP))
    with pytest.raises(NotImplementedError, match="drawn inside another's"):
        s.to_wire()


@pytest.mark.parametrize("order", ["warp first", "warp after"])
def test_put_start_and_end_on_after_a_warp_of_the_line_is_refused(order) -> None:
    """The ends are read from the line's own points: a geometry writer before the chain (a
    warp) moves them where the read does not look."""
    from .test_compile_hooks import Bend

    ln = _geometry_line(C.LEFT, C.RIGHT)
    s = TL.Scene(fps=30)
    s.add(ln)
    ends = ln.animate.put_start_and_end_on(C.DOWN, C.UP)
    s.timeline = TL.Sequential(Bend(ln), ends) if order == "warp first" else TL.Sequential(ends, Bend(ln))
    if order == "warp first":
        with pytest.raises(NotImplementedError, match="geometry"):
            s.to_wire()
    else:
        s.to_wire()


def test_a_subclass_of_line_keeps_its_own_put_start_and_end_on_and_set_angle() -> None:
    from palladion.geometry import Line
    from palladion.mobject.handle import is_view

    calls = []

    class Nudged(Line):
        def put_start_and_end_on(self, start, end):
            calls.append(("ends", is_view(self)))
            return self.shift(C.UP)

        def set_angle(self, angle, about_point=None):
            calls.append(("angle", is_view(self)))
            return self.shift(C.RIGHT)

    ln = Nudged(C.LEFT, C.RIGHT)
    for chain in (ln.animate.put_start_and_end_on(C.DOWN, C.UP), ln.animate.set_angle(1.0)):
        assert {c.prop for c in chain.changes()} == {"translation"}  # its own method's shift, recorded
    assert calls == [("ends", True), ("angle", True)]


def test_a_subclass_set_angle_that_delegates_to_lines_reaches_the_views_form() -> None:
    from palladion.geometry import Line

    calls = []

    class Logged(Line):
        def set_angle(self, angle, about_point=None):
            calls.append(angle)
            return super().set_angle(angle, about_point)

        def put_start_and_end_on(self, start, end):
            calls.append("ends")
            return super().put_start_and_end_on(start, end)

    plain, logged = Line(C.LEFT, C.RIGHT), Logged(C.LEFT, C.RIGHT)
    for make in (lambda ln: ln.animate.set_angle(1.0), lambda ln: ln.animate.put_start_and_end_on(C.DOWN, C.UP)):
        assert {c.prop for c in make(logged).changes()} == {c.prop for c in make(plain).changes()}
    assert calls == [1.0, "ends"]


def test_an_edited_copy_of_a_chain_leaves_the_originals_record_of_ends() -> None:
    from .test_compile_hooks import Bend

    ln = _geometry_line(C.LEFT, C.RIGHT)
    original = ln.animate
    original.copy().put_start_and_end_on(C.DOWN, C.UP)  # an edited copy, never played
    original.shift(C.UP)
    s = TL.Scene(fps=30)
    s.add(ln)
    s.timeline = TL.Sequential(Bend(ln), original)
    s.to_wire()  # the original reads no ends: a warp before it is fine


def test_an_arrows_set_angle_after_a_warp_of_its_tip_is_refused() -> None:
    from palladion.geometry import Arrow

    from .test_compile_hooks import Bend

    arrow = Arrow(C.LEFT, C.RIGHT)
    s = TL.Scene(fps=30)
    s.add(arrow)
    s.timeline = TL.Sequential(Bend(arrow.tip), arrow.animate.set_angle(1.0))
    with pytest.raises(NotImplementedError, match="geometry"):
        s.to_wire()
