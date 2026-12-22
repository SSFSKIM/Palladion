"""`.animate` on a member drawn inside an owner's node (C3 AD7; V3): the scene map of the
chain, `x -> A x + b`, is taken into the coordinates the member's node is drawn in
(its owner's frame, a glyph's placed origin with it), read at the clip's start; where
`A` commutes with that frame's linear part it is the same map there. Checked against
Manim's arithmetic on the member's points in the scene, at every frame of the run."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.core import FROM_CURRENT, Group
from palladion.core.nodes import UNSET
from palladion.ir import schema_fb as fb
from palladion.mobject.frame import quaternion_matrix
from palladion.mobject.owner import Owner
from palladion.timeline.animation import Animation, Change
from palladion.mobject.typeset import using_measure_provider
from palladion.rate import linear
from palladion.tex import MathTex, TexGlyph
from palladion.theme import constants as C
from palladion.theme.colors import RED

from .test_animate import LayoutStub, Played, square

P = fb.PropertyId
FRAMES = range(0, 31)


@pytest.fixture(autouse=True)
def fake():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


class Box(Owner):
    """A rigid owner of a plain core group: its members' nodes are its node's children."""

    def __init__(self, *members, key: str | None = None):
        super().__init__(Group(key=key, type_name="Box"), *members)


def _rz(a: float) -> np.ndarray:
    return np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1.0]])


class Run:
    """A scene's wire evaluated as the engine does it: each node's world is its parent's
    times `T · R · Rz(angle) · S` (a glyph's with its placed origin before it), and a
    handle's points are its local points under its node's world."""

    def __init__(self, scene: TL.Scene, handles, keys, spans=None):
        self.pl = Played(scene, *keys) if spans is None else Played(scene)
        if spans is not None:
            self.pl.spans = {self.pl.model.labels.index(k): span for k, span in zip(keys, spans, strict=True)}
        self.pl._reads = self._reads
        self.handles = {h.node: h for h in handles}
        self.local = {id(h): self._local_points(h) for h in handles}

    @staticmethod
    def _local_points(h) -> np.ndarray:
        if isinstance(h, TexGlyph):  # its ink box's corners about its placed origin
            em, it = h._em(), h.item
            x0, y0, x1, y1 = (v * em for v in it.ink)
            o = np.array([it.origin[0] * em, it.origin[1] * em, 0.0])
            return np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]]) - o
        return h._pts.copy() if "_pts" in h.__dict__ else None

    def _prop(self, node, prop, frame, left):
        return self.pl.model.value(self.pl.order.index(node), prop, frame, self.pl.spans, unset=UNSET[prop],
                                   reads=self._reads, left=left)

    def world(self, node, frame, left=False) -> np.ndarray:
        out = np.identity(4)
        path = []
        while node is not None:
            path.append(node)
            node = node.parent
        for n in reversed(path):
            t = np.array(self._prop(n, P.Translation, frame, left))
            q = self._prop(n, P.Rotation, frame, left)
            a = self._prop(n, P.Angle, frame, left)[0]
            s = np.array(self._prop(n, P.Scale, frame, left))
            L = np.identity(4)
            L[:3, :3] = quaternion_matrix(q) @ _rz(a) @ np.diag(s)
            L[:3, 3] = t
            h = self.handles.get(n)
            if isinstance(h, TexGlyph):
                L[:2, 3] += np.array(h.item.origin) * h._em()
            out = out @ L
        return out

    def points(self, h, frame, left=False, anchors=False) -> np.ndarray:
        W = self.world(h.node, frame, left)
        local = self.local[id(h)]
        if anchors and "_pts" in h.__dict__:  # a path's anchors: each cubic's ends (Manim's `get_anchors`)
            local = np.concatenate([local[0::4], local[3::4]])
        return local @ W[:3, :3].T + W[:3, 3]

    def _reads(self, frame, node, channel, prop, comp, captured, left=False):
        n = self.pl.order[node]
        if channel == fb.ReadChannel.Property:
            return self._prop(n, prop, frame, left)[comp]
        if channel == fb.ReadChannel.World:
            return self.world(n, frame, left)[comp % 4, comp // 4]
        assert channel in (fb.ReadChannel.AnchorBox, fb.ReadChannel.PointsBox)
        p = np.concatenate([self.points(h, frame, left, anchors=channel == fb.ReadChannel.AnchorBox)
                            for m, h in self.handles.items() if _under(m, n) and self.local[id(h)] is not None])
        return (p.min(axis=0) if comp < 3 else p.max(axis=0))[comp % 3]


def _under(node, top) -> bool:
    while node is not None:
        if node is top:
            return True
        node = node.parent
    return False


def _box_mid(p: np.ndarray) -> np.ndarray:
    return (p.min(axis=0) + p.max(axis=0)) / 2


def _scene(*top) -> TL.Scene:
    s = TL.Scene(fps=30)
    s.add(*top)
    return s


def run(top, handles, *anims) -> Run:
    """`anims` back to back, each keyed in order."""
    s = _scene(*top)
    keys = [f"a{i}" for i in range(len(anims))]
    for a, k in zip(anims, keys, strict=True):
        a.key = k
    s.timeline = TL.Sequential(*anims)
    return Run(s, handles, keys)


# -- Manim's picture of each edit, at progress r --------------------------------------------------
def _shift(S, r, c):
    return S + r * C.UP


def _scale_own(S, r, c):  # about the centre of what is animated, Manim's straight lines
    return S + r * ((c + 1.5 * (S - c)) - S)


def _scale_point(S, r, c):
    q = np.array([1.0, -1.0, 0.0])
    return S + r * ((q + 0.5 * (S - q)) - S)


def _rotate(S, r, c):  # the kernel turns about the centre (Manim ends there, cutting the chord)
    return c + (S - c) @ _rz(r * math.pi / 4).T


EDITS = {
    "shift": (lambda h: h.animate(rate_func=linear).shift(C.UP), _shift),
    "scale": (lambda h: h.animate(rate_func=linear).scale(1.5), _scale_own),
    "scale about a point": (lambda h: h.animate(rate_func=linear).scale(0.5, about_point=(1.0, -1.0, 0.0)),
                            _scale_point),
    "rotate": (lambda h: h.animate(rate_func=linear).rotate(math.pi / 4), _rotate),
}


def _posed(owner, pose: str):
    if pose == "moved, scaled and turned":
        owner.scale(1.5).rotate(0.4).shift(C.LEFT + 0.5 * C.DOWN)
    return owner


def agrees(r: Run, drawn, manim, frames=FRAMES, ride=None) -> None:
    """Each of `drawn`'s points at every frame are Manim's from where they start (the
    centre of all of them, at frame 0, is the about-point); `ride(S, frame)` carries a
    picture with an owner's own animation."""
    starts = [r.points(h, 0) for h in drawn]
    c = _box_mid(np.concatenate(starts))
    for f in frames:
        for h, S in zip(drawn, starts, strict=True):
            want = manim(S, f / 30, c)
            if ride is not None:
                want = ride(want, f)
            np.testing.assert_allclose(r.points(h, f), want, atol=1e-9, err_msg=f"{h!r} at frame {f}")


# -- owner by owner --------------------------------------------------------------------------------
@pytest.mark.parametrize("pose", ["as made", "moved, scaled and turned"])
@pytest.mark.parametrize("edit", list(EDITS))
def test_a_part_of_an_equation(edit, pose) -> None:
    eq = _posed(MathTex("x", "y"), pose)
    write, manim = EDITS[edit]
    anim = write(eq[1])
    (g,) = eq[1].submobjects
    r = run([eq], [eq, g], anim)
    if pose == "as made":  # a part of an equation turned off a quarter turn refuses its extent (V6's rule)
        np.testing.assert_allclose(_box_mid(r.points(g, 0)), eq[1].get_center(), atol=1e-12)  # the model is the SDK's
    agrees(r, [g], manim)


@pytest.mark.parametrize("edit", list(EDITS))
def test_a_declared_glyph(edit) -> None:
    eq = _posed(MathTex("x", "+y"), "moved, scaled and turned")
    g = eq.declare_glyphs()[2]
    write, manim = EDITS[edit]
    r = run([eq], [eq, g], write(g))
    agrees(r, [g], manim)


@pytest.mark.parametrize("pose", ["as made", "moved, scaled and turned"])
@pytest.mark.parametrize("edit", list(EDITS))
def test_a_member_of_a_plain_group_under_an_owner(edit, pose) -> None:
    a, b = square(at=(1.0, 0.5)), M.VMobject().set_points_as_corners([[3, 0, 0], [4.5, 0, 0], [3.5, 1, 0]])
    grp = M.VGroup(a, b)
    box = _posed(Box(grp), pose)
    write, manim = EDITS[edit]
    r = run([box], [box, a, b], write(grp))
    agrees(r, [a, b], manim)


@pytest.mark.parametrize("edit", list(EDITS))
def test_a_member_under_axes(edit) -> None:
    from palladion.plot import Axes

    ax = Axes(x_range=(-2, 2, 1), y_range=(-1, 1, 1), x_length=4, y_length=2)
    ax.scale(1.5).rotate(0.4).shift(C.LEFT)
    tip = ax.x_axis.tip
    write, manim = EDITS[edit]
    r = run([ax], [ax, tip], write(tip))
    agrees(r, [tip], manim)


def test_a_whole_turn_of_a_member_is_about_its_point() -> None:
    """A turn by a whole circle has no fixed point: it is about the turn's own point,
    taken into the member's frame."""
    eq = _posed(MathTex("x", "y"), "moved, scaled and turned")
    (g,) = eq[1].submobjects
    q = np.array([1.0, 2.0, 0.0])
    r = run([eq], [eq, g], eq[1].animate(rate_func=linear).rotate(2 * math.pi, about_point=q))
    agrees(r, [g], lambda S, p, c: q + (S - q) @ _rz(p * 2 * math.pi).T)


@pytest.mark.parametrize("pose", ["as made", "moved, scaled and turned"])
def test_a_chain_reads_a_members_box_as_its_scale_left_it(pose) -> None:
    """Every edit of a member's chain is recorded in the scene's coordinates, so a read
    after a scale (`next_to`) sees the box the scale left, as Manim's would."""
    eq = _posed(MathTex("x", "y"), pose)
    other = square(at=(2.0, 1.0))
    anim = eq[1].animate(rate_func=linear).scale(2).next_to(other, C.RIGHT)
    (g,) = eq[1].submobjects
    r = run([eq, other], [eq, *eq.declare_glyphs(), other], anim)
    S = r.points(g, 0)
    c = _box_mid(S)
    T = c + 2 * (S - c)
    o = r.points(other, 0)
    target = np.array([o[:, 0].max(), _box_mid(o)[1], 0.0]) + C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER * C.RIGHT
    T = T + (target - np.array([T[:, 0].min(), _box_mid(T)[1], 0.0]))
    for f in FRAMES:
        np.testing.assert_allclose(r.points(g, f), S + (f / 30) * (T - S), atol=1e-9, err_msg=f"frame {f}")


# -- the owner moving while the member does -------------------------------------------------------
@pytest.mark.parametrize("owner_edit", ["shift", "rotate"])
def test_a_members_change_rides_its_owner_moved_beside_it(owner_edit) -> None:
    """The member's map is fixed in its owner's coordinates at the clip's start, so the
    owner's own animation carries it. (Manim instead lets whichever animation comes last
    in the group write the member's points.)"""
    eq = _posed(MathTex("x", "y"), "moved, scaled and turned")
    (g,) = eq[1].submobjects
    if owner_edit == "shift":
        own = eq.animate(rate_func=linear, key="own").shift(C.RIGHT)

        def ride(p, f):
            return p + (f / 30) * C.RIGHT
    else:
        own = eq.animate(rate_func=linear, key="own").rotate(0.6)

        def ride(p, f):
            return c_eq + (p - c_eq) @ _rz(0.6 * f / 30).T
    part = eq[1].animate(rate_func=linear, key="part").scale(1.5)
    s = _scene(eq)
    s.timeline = TL.Parallel(own, part)
    r = Run(s, [eq, *eq.declare_glyphs()], ["own", "part"], spans=[(0, 30), (0, 30)])
    # the equation's centre as the engine reads it: the SDK refuses the read of a turned equation's extent
    c_eq = _box_mid(np.concatenate([r.points(h, 0) for h in eq.declare_glyphs()]))
    agrees(r, [g], _scale_own, ride=ride)


def test_a_member_turned_before_its_owner_is_stretched_keeps_manims_picture() -> None:
    a = square(at=(1.0, 0.5))
    box = Box(a)
    turn = a.animate(rate_func=linear).rotate(math.pi / 4)
    stretch = box.animate(rate_func=linear).stretch(2.0, 0, about_point=C.ORIGIN)
    r = run([box], [box, a], turn, stretch)
    S = r.points(a, 0)
    c = _box_mid(S)
    turned = _rotate(S, 1.0, c)
    np.testing.assert_allclose(r.points(a, 30), turned, atol=1e-9)
    np.testing.assert_allclose(r.points(a, 60), turned * [2.0, 1.0, 1.0], atol=1e-9)


# -- refusals ----------------------------------------------------------------------------------------
def test_a_turn_under_an_owner_stretched_unevenly_is_refused() -> None:
    eq = MathTex("x", "y").stretch(2.0, 0)
    s = _scene(eq)
    s.timeline = eq[1].animate.rotate(0.3)
    with pytest.raises(NotImplementedError, match=r"turns .* stretched unevenly.*animate the owner"):
        s.to_wire()


def test_an_uneven_stretch_under_a_turned_owner_is_refused() -> None:
    a = square()
    box = Box(a).rotate(0.4)
    s = _scene(box)
    s.timeline = a.animate.stretch(2.0, 0)
    with pytest.raises(NotImplementedError, match=r"stretches .* unevenly.*turned.*animate the owner"):
        s.to_wire()


@pytest.mark.parametrize("order", ["beside", "after the owner's stretch"])
def test_a_member_turn_with_an_owner_stretched_by_a_clip_is_refused(order) -> None:
    eq = MathTex("x", "y")
    s = _scene(eq)
    stretch, turn = eq.animate.stretch(2.0, 0), eq[1].animate.rotate(0.3)
    s.timeline = TL.Parallel(stretch, turn) if order == "beside" else TL.Sequential(stretch, turn)
    with pytest.raises(NotImplementedError, match=r"turns Glyph, drawn inside MathTex, and AnimationBuilder stretches MathTex unevenly"):
        s.to_wire()


def test_a_member_stretch_with_an_owner_turned_by_a_clip_is_refused() -> None:
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Parallel(box.animate.rotate(0.3), a.animate.stretch(2.0, 0))
    with pytest.raises(NotImplementedError, match=r"stretches VMobject unevenly, drawn inside Box, and AnimationBuilder turns Box"):
        s.to_wire()


@pytest.mark.parametrize("move", [lambda a: a.animate.shift(C.RIGHT), lambda a: a.animate.scale(2.0)])
def test_a_members_edit_under_an_owner_a_clip_collapsed_is_refused_naming_the_clip(move) -> None:
    # Manim moves the member's points wherever its owner left them; through an owner's map
    # of scale 0 the move has no measure in the member's coordinates (it would come out 0)
    a = square()
    box = Box(a)
    s = _scene(box)
    collapse = box.animate.scale(0.0)
    collapse.key = "collapse"
    s.timeline = TL.Sequential(collapse, move(a))
    with pytest.raises(NotImplementedError, match=r"collapsed.*AnimationBuilder 'collapse'"):
        s.to_wire()


def test_a_members_edit_before_its_owner_is_collapsed_compiles_and_a_later_scale_keeps_it_collapsed() -> None:
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Sequential(a.animate.shift(C.RIGHT), box.animate.scale(0.0))
    s.to_wire()
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Sequential(box.animate(key="collapse").scale(0.0), box.animate(key="halve").scale(0.5),
                               a.animate.shift(C.RIGHT))
    with pytest.raises(NotImplementedError, match="by AnimationBuilder 'collapse'"):  # 0 times 0.5 is still 0
        s.to_wire()


def test_the_collapse_is_named_in_the_timelines_order_not_the_order_clips_were_written() -> None:
    # a Succession's member under a rate other than linear is written after the leaves: the
    # order of writing is not the order of the timeline
    a = square()
    box = Box(a)
    s = _scene(box)
    double = TL.Succession(box.animate(key="double").scale(2.0), rate_func=lambda p: p * p)
    s.timeline = TL.Sequential(double, box.animate(key="collapse").scale(0.0), box.animate(key="halve").scale(0.5),
                               a.animate.shift(C.RIGHT))
    with pytest.raises(NotImplementedError, match="by AnimationBuilder 'collapse'"):
        s.to_wire()


@pytest.mark.parametrize("owner", ["flip", "shrink", "grow"])
def test_a_members_edit_beside_a_clip_that_may_collapse_its_owner_is_refused_naming_it(owner) -> None:
    # The member's map is read through its owner's at the clip's start, an instant the solve
    # places: beside a clip whose scale crosses or reaches 0, the compile cannot prove that
    # map invertible there (the flip passes 0 exactly where the move starts: it would never
    # move). Pinned Manim gives no picture to build here: both animations write the member's
    # points, the later in the group winning each frame, and at the end the owner's finish
    # puts it back at its start (x 1 at t = 2, then 0 on finish).
    a = square()
    box = Box(a)
    s = _scene(box)
    by = {"flip": -1.0, "shrink": 0.0, "grow": 2.0}[owner]
    scale = box.animate(run_time=2, rate_func=linear, key="own").scale(by)
    if owner == "grow":  # it starts at 0, where a clip before both left it
        s.timeline = TL.Sequential(box.animate(key="squash").scale(0.0),
                                   TL.Parallel(scale, a.animate(rate_func=linear).shift(C.RIGHT)))
    else:
        s.timeline = TL.Parallel(scale, TL.Sequential(TL.Wait(1), a.animate(rate_func=linear).shift(C.RIGHT)))
    with pytest.raises(NotImplementedError, match="may collapse it to a scale of 0: AnimationBuilder 'own'"):
        s.to_wire()


class ScaleTween(Animation):
    """A tween of its subject's node's scale from an authored start (not the current value)."""

    def __init__(self, mob, start, to, rate=None, **kw):
        super().__init__(mob, run_time=2, rate_func=linear, **kw)
        self.from_, self.to, self.rate = start, to, rate

    def emit(self, compiler, interval) -> None:
        kw = {} if self.rate is None else {"rate": self.rate}
        compiler.tween(self.mobjects[0].node, "scale", start=self.from_, to=self.to, during=interval, **kw)


@pytest.mark.parametrize(("start", "to", "refused"), [
    ((-1.0, -1.0, 1.0), (1.0, 1.0, 1.0), True),  # its authored start crosses 0 to its end
    ((-2.0, -2.0, 1.0), (-1.0, -1.0, 1.0), False),  # it never reaches 0, whatever the owner held before
])
def test_the_collapse_beside_reads_a_tweens_authored_start(start, to, refused) -> None:
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Parallel(ScaleTween(box, start, to, key="own"),
                             TL.Sequential(TL.Wait(1), a.animate(rate_func=linear).shift(C.RIGHT)))
    if refused:
        with pytest.raises(NotImplementedError, match="may collapse it to a scale of 0: ScaleTween 'own'"):
            s.to_wire()
    else:
        s.to_wire()


def test_the_collapse_beside_reads_a_tweens_ends_under_its_rate() -> None:
    # from -1 to 1 under 1 - t runs from 1 to -1: 0 at 1 s, where the member's move starts
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Parallel(ScaleTween(box, (-1.0, -1.0, 1.0), (1.0, 1.0, 1.0), rate=lambda t: 1 - t, key="own"),
                             TL.Sequential(TL.Wait(1), a.animate(rate_func=linear).shift(C.RIGHT)))
    with pytest.raises(NotImplementedError, match=r"ScaleTween 'own' .* takes its scale from \(1, 1, 1\) to "
                                                  r"\(-1, -1, 1\)"):
        s.to_wire()


class ScaleByTracker(Animation):
    """Scales its subject's node by a tracker's value: where it ends is the engine's."""

    def __init__(self, mob, t, **kw):
        super().__init__(mob, **kw)
        self.t = t

    def changes(self):
        k = self.t.node.read("value", 0)
        return [Change(self.mobjects[0].node, "scale", lambda p, cur: (cur[0] * k, cur[1], cur[2]))]


def test_a_known_zero_end_beside_is_refused_with_an_unknown_start() -> None:
    # the owner's scale when the tween starts is the engine's (an earlier clip scaled it by a
    # tracker); the end the tween writes, 0, is known
    t = M.ValueTracker(1.0)
    a = square()
    box = Box(a)
    s = _scene(box, t)
    s.timeline = TL.Sequential(ScaleByTracker(box, t),
                               TL.Parallel(ScaleTween(box, FROM_CURRENT, (0.0, 1.0, 1.0), key="own"),
                                           TL.Sequential(TL.Wait(1), a.animate(rate_func=linear).shift(C.RIGHT))))
    with pytest.raises(NotImplementedError, match="may collapse it to a scale of 0: ScaleTween 'own'"):
        s.to_wire()


@pytest.mark.parametrize("by", [2.0, 0.5])
def test_a_members_edit_beside_a_clip_that_keeps_its_owner_uncollapsed_compiles(by) -> None:
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Parallel(box.animate(run_time=2, rate_func=linear).scale(by),
                             TL.Sequential(TL.Wait(1), a.animate(rate_func=linear).shift(C.RIGHT)))
    s.to_wire()


# -- an owner's box is Manim's VGroup's: its members' anchors ----------------------------------------
def _curved():
    from palladion.geometry import Arc, Square

    return Arc(radius=1, start_angle=0.25, angle=2.5), Square(0.5).shift((1, -1, 0))


def test_an_owners_box_with_a_curved_member_is_its_members_anchors() -> None:
    # Manim's VGroup of these (pinned 0.20.1) centres at (0.16285, -0.12625); every control
    # point (Manim's Group) gives -0.12256
    box, group = Box(*_curved()), M.VGroup(*_curved())
    np.testing.assert_allclose(box.get_center(), group.get_center(), atol=1e-12)
    np.testing.assert_allclose(box.get_center()[:2], [0.16285, -0.12625], atol=1e-5)
    np.testing.assert_allclose(box.get_corner(C.UL), group.get_corner(C.UL), atol=1e-12)
    box.scale(2).rotate(0.4)
    group.scale(2).rotate(0.4)
    for m, g in zip(box.submobjects, group.submobjects, strict=True):
        np.testing.assert_allclose(m.get_all_points(), g.get_all_points(), atol=1e-12)


def test_an_owners_animated_scale_with_a_curved_member_ends_on_manims_points() -> None:
    arc, sq = _curved()
    box = Box(arc, sq)
    want = M.VGroup(*_curved()).scale(2).rotate(0.4)
    r = run([box], [box, arc, sq], box.animate(rate_func=linear).scale(2).rotate(0.4))
    for h, g in zip((arc, sq), want.submobjects, strict=True):
        np.testing.assert_allclose(r.points(h, 30), g.get_all_points(), atol=1e-9)


def test_the_engine_scales_an_owner_with_a_curved_member_about_manims_centre(pld_ir) -> None:
    from .test_animate import _affine, _draws

    arc, sq = _curved()
    for h in (arc, sq):
        h.set_stroke(width=0).set_fill(RED, opacity=1.0)
    box = Box(arc, sq)
    start = [h.get_all_points() for h in (arc, sq)]
    want = [g.get_all_points() for g in M.VGroup(*_curved()).scale(2).rotate(0.4).submobjects]
    s = _scene(box)
    s.timeline = box.animate(rate_func=linear, key="own").scale(2).rotate(0.4)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    local = [h._pts for h in (arc, sq)]

    def engine(frame):
        return [(np.c_[pts[:, :2], np.ones(len(pts))] @ _affine(d).T)[:, :2]
                for pts, d in zip(local, _draws(pld_ir, frame), strict=True)]

    S0 = np.concatenate([x[:, :2] for x in start])
    V, *_ = np.linalg.lstsq(np.c_[S0, np.ones(len(S0))], np.concatenate(engine(0)), rcond=None)
    W = np.concatenate([x[:, :2] for x in want])
    np.testing.assert_allclose(np.concatenate(engine(30)), np.c_[W, np.ones(len(W))] @ V, atol=2e-4)


def test_a_layout_items_scale_is_about_its_centre_in_its_slots_coordinates() -> None:
    a = square(at=(1.0, 0.5))
    row = LayoutStub(a)
    row.scale(2.0, about_point=(0.0, 0.0, 0.0))
    s = _scene(row)
    s.timeline = a.animate(rate_func=linear, key="grow").scale(2.0)
    r = Run(s, [row, a], ["grow"])
    start = r.points(a, 0)
    centre = (start.min(axis=0) + start.max(axis=0)) / 2
    np.testing.assert_allclose(r.points(a, 15), centre + 1.5 * (start - centre), atol=1e-9)


def test_a_members_line_is_put_on_new_ends_through_its_owners_frame() -> None:
    from palladion.geometry import Line

    line = Line(C.LEFT, C.RIGHT)
    box = Box(line)
    box.scale(2.0, about_point=C.ORIGIN).rotate(0.3, about_point=C.ORIGIN).shift(0.5 * C.RIGHT)
    s = _scene(box)
    s.timeline = line.animate(rate_func=linear, key="ends").put_start_and_end_on(C.DOWN, C.UP)
    r = Run(s, [box, line], ["ends"])
    first = r.points(line, 0)[[0, -1]]
    for k in (12, 30):
        np.testing.assert_allclose(r.points(line, k)[[0, -1]],
                                   (1 - k / 30) * first + k / 30 * np.array([C.DOWN, C.UP]), atol=1e-9)


# -- the engine --------------------------------------------------------------------------------------
def test_the_engine_scales_a_member_through_its_owners_frame(pld_ir) -> None:
    """The proof that the engine honours an animated member's node and the captured
    reads of its frame: its draws agree with the model at every frame given."""
    from .test_animate import engine_agrees

    a, b = square(at=(1.0, 0.5)), square(at=(-2.0, 0.0))
    box = Box(a, b)
    box.scale(1.5).rotate(0.4).shift(C.LEFT)
    s = _scene(box)
    grow = a.animate(rate_func=linear, key="grow").scale(2.0).shift(C.UP)
    s.timeline = grow
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    r = Run(s, [box, a, b], ["grow"])
    keys = _keys(pld_ir)
    assert len(keys) == 30 and len({k["overlay"] for k in keys}) == 30  # each frame of the change differs
    r.pl.local = r.local
    r.pl.points = r.points
    engine_agrees(pld_ir, r.pl, [a, b], (0, 10, 15, 29))


@pytest.mark.xfail(strict=True, reason="pld-ir build binds no glyph until K9.b (the daemon's build does)")
def test_the_engine_moves_a_part_of_an_equation(pld_ir) -> None:
    eq = MathTex("x", "y", key="eq")
    s = _scene(eq)
    s.timeline = eq[1].animate(rate_func=linear, key="move").shift(C.UP)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    keys = _keys(pld_ir)
    assert keys[0]["overlay"] != keys[15]["overlay"] != keys[29]["overlay"]


def _keys(pld_ir) -> list[dict]:
    import json
    import subprocess

    out = subprocess.run([pld_ir.exe, "keys", str(pld_ir.tmp / "scene.pldn")], capture_output=True, text=True,
                         check=True)
    return [json.loads(line) for line in out.stdout.splitlines() if line.strip()]


# -- a review's cases (5c3ab3ca..bb5ba7e1) -----------------------------------------------------------
class Pair(Box):
    def grow_then_nudge(self):
        self.scale(2, about_point=C.ORIGIN)
        self.submobjects[0].shift(C.RIGHT)
        return self

    def nudge_then_grow(self):
        self.submobjects[0].shift(C.RIGHT)
        self.scale(2, about_point=C.ORIGIN)
        return self

    def stretch_then_turn(self):
        self.stretch(2, 0, about_point=C.ORIGIN)
        self.submobjects[0].rotate(0.3, about_point=C.ORIGIN)
        return self

    def turn_then_stretch(self):
        self.rotate(0.3, about_point=C.ORIGIN)
        self.submobjects[0].stretch(2, 0, about_point=C.ORIGIN)
        return self


@pytest.mark.parametrize("order", ["grow_then_nudge", "nudge_then_grow"])
def test_an_owners_and_a_members_edits_in_one_chain_keep_their_order(order) -> None:
    """Manim edits the points in the order written: a member's move after its owner's
    scale is not scaled by it."""
    a = square()
    box = Pair(a)
    r = run([box], [box, a], getattr(box.animate(rate_func=linear), order)())
    S = r.points(a, 0)
    end = 2 * S + C.RIGHT if order == "grow_then_nudge" else 2 * (S + C.RIGHT)
    np.testing.assert_allclose(r.points(a, 30), end, atol=1e-9)


@pytest.mark.parametrize("order, match", [("stretch_then_turn", "turns"), ("turn_then_stretch", "stretches")])
def test_a_members_edit_its_owners_earlier_edit_makes_a_shear_of_is_refused(order, match) -> None:
    a = square()
    box = Pair(a)
    with pytest.raises(NotImplementedError, match=rf"{match} .* after its owner .* in the same chain"):
        getattr(box.animate, order)()


def test_a_local_turn_of_a_member_beside_an_owners_stretch_compiles() -> None:
    """A clip that writes a member's own angle asks nothing of the scene's coordinates."""
    class LocalTurn(TL.Animation):
        def changes(self):
            return [TL.Change(self.mobjects[0].node, "angle", lambda p, cur: (cur[0] + 0.3 * p,))]

    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Sequential(box.animate.stretch(2.0, 0), LocalTurn(a))
    s.to_wire()


@pytest.mark.parametrize("where", ["a member", "on the scene"])
def test_a_depth_stretch_of_a_node_tilted_by_itself_is_refused(where) -> None:
    inner = Box(square())
    inner.rotate(math.pi / 2, axis=C.RIGHT)
    top = Box(inner) if where == "a member" else inner
    s = _scene(top)
    s.timeline = inner.animate.stretch(2.0, 2, about_point=C.ORIGIN)
    with pytest.raises(NotImplementedError, match="whose node is turned"):
        s.to_wire()


def test_a_member_turns_under_an_owner_scaled_by_one_expression() -> None:
    from palladion import expr as X

    a = square()
    box = Box(a)
    k = 1 + X.time()
    box.node.scale = (k, k, k)
    s = _scene(box)
    s.timeline = a.animate.rotate(0.3)
    s.to_wire()


def test_an_owners_tiny_uneven_scale_is_uneven() -> None:
    a = square()
    box = Box(a)
    box.node.scale = (1e-13, 2e-13, 1.0)
    s = _scene(box)
    s.timeline = a.animate.rotate(0.3)
    with pytest.raises(NotImplementedError, match="stretched unevenly"):
        s.to_wire()


# -- the verification's cases (2c75c4b2..911c90d7) -----------------------------------------------------
class Chained(Box):
    def nudge_then_grow_about_centre(self):
        self[0].shift(C.RIGHT)
        self.scale(2)
        return self

    def size_by_height_then_nudge(self):
        self.scale(self[0].height, about_point=C.ORIGIN)
        self[0].shift(C.RIGHT)
        return self

    def move_then_grow_member(self):
        self.shift(C.RIGHT)
        self[0].scale(2)
        return self

    def turn_member_then_stretch(self):
        self[0].rotate(0.3, about_point=C.ORIGIN)
        self.stretch(2, 0, about_point=C.ORIGIN)
        return self

    def quarter_turn_then_stretch_member(self):
        self.rotate(math.pi / 2, about_point=C.ORIGIN)
        self[0].stretch(2, 0, about_point=C.ORIGIN)
        return self

    def move_then_nudge_member(self, n):
        self.shift(C.RIGHT)
        for _ in range(n):
            self[0].shift(0.01 * C.UP)
        return self

    def size_by_width_then_turn_member(self):
        self.scale(self[0].width, about_point=C.ORIGIN)
        self[0].rotate(0.3, about_point=C.ORIGIN)
        return self


def test_an_owners_box_read_after_its_members_edit_is_refused() -> None:
    """The owner's centre after a member moved is the union of what its members became,
    which its own box read does not see."""
    box = Chained(square())
    with pytest.raises(NotImplementedError, match="after its member .* was moved or sized in the same chain"):
        box.animate.nudge_then_grow_about_centre()


def test_a_members_edit_after_its_owner_is_sized_by_a_read_length_is_refused() -> None:
    """The owner's map may be singular (a flat line sized by its height): the member's
    edit is never divided by it."""
    box = Chained(M.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0]]))
    with pytest.raises(NotImplementedError, match="sized by a length read at the start"):
        box.animate.size_by_height_then_nudge()


def test_a_members_box_after_its_owners_moves_is_read_where_they_left_it() -> None:
    a = square()
    box = Chained(a)
    r = run([box], [box, a], box.animate(rate_func=linear).move_then_grow_member())
    S = r.points(a, 0) + C.RIGHT
    c = _box_mid(S)
    np.testing.assert_allclose(r.points(a, 30), c + 2 * (S - c), atol=1e-9)


@pytest.mark.parametrize("method, end", [
    ("turn_member_then_stretch", lambda S: (S @ _rz(0.3).T) * [2.0, 1.0, 1.0]),
    ("quarter_turn_then_stretch_member", lambda S: (S @ _rz(math.pi / 2).T) * [2.0, 1.0, 1.0]),
])
def test_a_member_turn_and_an_owner_stretch_in_one_chain_end_where_manims_do(method, end) -> None:
    a = square(at=(0.5, 0.25))
    box = Chained(a)
    r = run([box], [box, a], getattr(box.animate(rate_func=linear), method)())
    np.testing.assert_allclose(r.points(a, 30), end(r.points(a, 0)), atol=1e-9)


def test_a_member_turns_after_its_owner_is_scaled_by_a_read_length() -> None:
    a = square(side=0.5, at=(0.5, 0.25))
    box = Chained(a)
    r = run([box], [box, a], box.animate(rate_func=linear).size_by_width_then_turn_member())
    S = r.points(a, 0)
    np.testing.assert_allclose(r.points(a, 30), (0.5 * S) @ _rz(0.3).T, atol=1e-9)


def test_a_depth_stretch_of_a_node_turned_about_out_by_its_quaternion_compiles() -> None:
    b = Box(square())
    b.node.rotation = (0.0, 0.0, math.sin(0.2), math.cos(0.2))
    s = _scene(b)
    s.timeline = b.animate.stretch(2.0, 2, about_point=C.ORIGIN)
    s.to_wire()


def test_a_changes_finish_is_its_sixth_argument() -> None:
    def fin(cur):
        return cur

    c = TL.Change(None, "opacity", lambda p, cur: cur, None, False, fin)
    assert c.finish is fin and c.from_scene is False


# -- the verification's cases (51666cdd) ------------------------------------------------------------
def test_one_chain_in_a_group_is_still_one_chain() -> None:
    a = square(at=(0.5, 0.25))
    box = Chained(a)
    s = _scene(box)
    s.timeline = TL.AnimationGroup(box.animate.turn_member_then_stretch())
    s.to_wire()


def test_two_chains_one_custom_animation_returns_are_two_chains() -> None:
    a = square()
    box = Box(a)
    turn, stretch = a.animate.rotate(0.3), box.animate.stretch(2.0, 0)

    class Both(TL.Animation):
        def changes(self):
            return turn.changes() + stretch.changes()

    s = _scene(box)
    s.timeline = Both(a, box)
    with pytest.raises(NotImplementedError, match="stretches Box unevenly"):
        s.to_wire()


def test_a_chain_of_moves_composes_nothing_on_the_scene_and_once_per_move_under_an_owner(monkeypatch) -> None:
    from palladion.mobject import animate as A
    from palladion.mobject import lowering

    calls = []
    real_composed, real_conjugated = A._composed, lowering._conjugated
    monkeypatch.setattr(A, "_composed", lambda v: calls.append("composed") or real_composed(v))
    monkeypatch.setattr(lowering, "_conjugated", lambda *a: calls.append("conjugated") or real_conjugated(*a))
    chain = square().animate
    for _ in range(64):
        chain.shift(0.01 * C.RIGHT)
    assert calls == []
    a = square()
    box = Chained(a)
    box.animate.move_then_nudge_member(64)
    assert calls.count("conjugated") == 64 and "composed" not in calls


# -- V5's cases for round 3 ---------------------------------------------------------------------------
def test_a_turn_about_out_after_a_tilt_by_a_clip_is_refused() -> None:
    a = square()

    class Tilt(TL.Animation):
        def changes(self):
            q = (math.sin(0.4), 0.0, 0.0, math.cos(0.4))
            return [TL.Change(self.mobjects[0].node, "rotation", lambda p, cur: q)]

    s = _scene(a)
    s.timeline = TL.Sequential(Tilt(a), a.animate.rotate(0.3))
    with pytest.raises(NotImplementedError, match="AnimationBuilder turns VMobject about OUT, and Tilt writes its rotation"):
        s.to_wire()
    s.timeline = TL.Sequential(a.animate.rotate(0.3), Tilt(a))  # the other order is exact
    s.to_wire()


def test_a_family_walk_during_emission_reads_a_path_an_earlier_leaf_moved() -> None:
    sq, c = square(), square(at=(2.0, 0.0))

    class Walk(TL.Animation):
        def changes(self):
            assert all(m._carries() and m._has_own_points() for m in (sq, c))
            return []

    s = _scene(sq, c)
    s.timeline = TL.Sequential(sq.animate.shift(C.UP), Walk(M.VGroup(sq, c)))
    s.to_wire()


def test_a_refusal_from_a_constructor_names_the_class() -> None:
    import palladion
    from pathlib import Path

    from palladion.mobject.handle import _authored_method

    src = "class Made:\n    def __init__(self, ask):\n        self.name = ask()\n"
    ns: dict = {}
    exec(compile(src, str(Path(palladion.__file__).parent / "made.py"), "exec"), ns)
    assert ns["Made"](_authored_method).name == "Made"


# -- the verification's tilt cases (66268642) ----------------------------------------------------------
class Tilt(TL.Animation):
    def changes(self):
        q = (math.sin(math.pi / 4), 0.0, 0.0, math.cos(math.pi / 4))
        return [TL.Change(self.mobjects[0].node, "rotation", lambda p, cur: q)]


def test_a_tilt_beside_a_turn_about_out_in_one_group_is_refused() -> None:
    a = square()
    s = _scene(a)
    s.timeline = TL.AnimationGroup(Tilt(a), a.animate.rotate(math.pi / 2, about_point=C.ORIGIN))
    with pytest.raises(NotImplementedError, match="may turn it out of the plane"):
        s.to_wire()


def test_a_local_angle_after_a_tilt_compiles() -> None:
    """A clip of the node's own angle is what `T · R · Rz(angle)` draws: nothing to refuse."""
    class LocalAngle(TL.Animation):
        def changes(self):
            return [TL.Change(self.mobjects[0].node, "angle", lambda p, cur: (cur[0] + 0.3 * p,))]

    a = square()
    s = _scene(a)
    s.timeline = TL.Sequential(Tilt(a), LocalAngle(a))
    s.to_wire()


def test_a_rotation_writer_is_planar_only_when_its_tween_says_so() -> None:
    class SetIdentity(TL.Animation):
        def changes(self):
            return [TL.Change(self.mobjects[0].node, "rotation", lambda p, cur: (0.0, 0.0, 0.0, 1.0))]

    class SpinAboutOut(TL.Animation):
        def changes(self):
            end = (0.0, 0.0, math.sin(0.2), math.cos(0.2))
            return [TL.Change(self.mobjects[0].node, "rotation", lambda p, cur: end,
                              tween=((0.0, 0.0, 0.0, 1.0), end, linear))]

    a = square()
    s = _scene(a)
    s.timeline = TL.Sequential(SetIdentity(a), a.animate.rotate(0.2))
    with pytest.raises(NotImplementedError, match="SetIdentity writes its rotation, which may turn it out of the plane"):
        s.to_wire()
    s.timeline = TL.Sequential(SpinAboutOut(a), a.animate.rotate(0.2))
    s.to_wire()

    class SpinAboutOutInArrays(TL.Animation):  # the same tween, its ends as arrays (the core takes them)
        def changes(self):
            end = np.array([0.0, 0.0, math.sin(0.2), math.cos(0.2)])
            return [TL.Change(self.mobjects[0].node, "rotation", lambda p, cur: tuple(end),
                              tween=(np.array([0.0, 0.0, 0.0, 1.0]), end, linear))]

    s.timeline = TL.Sequential(SpinAboutOutInArrays(a), a.animate.rotate(0.2))
    s.to_wire()


# -- the combined review's cases (2f60ba98) ---------------------------------------------------------
def test_a_members_move_off_its_cards_plane_is_refused_and_one_along_it_is_converted() -> None:
    """A card draws what it holds by x and y alone: a move along its normal would not be
    drawn, so it is refused, as a base edit's depth is; a move along the card converts."""
    sq = square()
    card = M.InWorld(sq)
    card.rotate(math.pi / 2, axis=C.UP)
    s = _scene(card)
    s.timeline = sq.animate.shift(C.RIGHT)
    with pytest.raises(NotImplementedError, match="off that plane"):
        s.to_wire()
    s.timeline = sq.animate(rate_func=linear, key="up").shift(C.UP)
    r = Run(s, [card, sq], ["up"])
    np.testing.assert_allclose(r.points(sq, 30), r.points(sq, 0) + C.UP, atol=1e-12)


def test_a_members_scale_about_a_read_point_on_a_card_is_refused_as_unproved() -> None:
    sq = square()
    card = M.InWorld(sq)
    s = _scene(card)
    s.timeline = sq.animate.scale(2)
    with pytest.raises(NotImplementedError, match="cannot be proved to keep it on that plane"):
        s.to_wire()
    s.timeline = sq.animate.scale(2, about_point=C.ORIGIN)  # a point on the plane, given as numbers
    s.to_wire()


def test_a_member_a_prepare_adds_to_a_card_is_checked_for_depth_on_the_first_build() -> None:
    deep = M.VMobject().set_points_as_corners([[0, 0, 1], [1, 0, 1], [1, 1, 1]])
    card = M.InWorld(square())

    class Adds(TL.Animation):
        def _prepare(self):
            if deep not in card.submobjects:
                card.add(deep)

    s = _scene(card)
    s.timeline = Adds(card)
    with pytest.raises(ValueError, match="lies on the in-world plane"):
        s.to_wire()


def test_an_owners_members_list_passed_to_its_own_chain_is_viewed() -> None:
    class Nudging(Box):
        def nudge(self, members):
            for m in members:
                m.shift(0.1 * C.UP)
            return self

    a, b = square(), square(at=(2.0, 0.0))
    box = Nudging(a, b)
    r = run([box], [box, a, b], box.animate(rate_func=linear).nudge(box.submobjects))
    np.testing.assert_allclose(r.points(b, 30), r.points(b, 0) + 0.1 * C.UP, atol=1e-12)


def test_a_member_turn_after_its_owner_is_tilted_by_a_clip_is_refused() -> None:
    a = square()
    box = Box(a)
    s = _scene(box)
    s.timeline = TL.Sequential(Tilt(box), a.animate.rotate(math.pi / 2, about_point=C.ORIGIN))
    with pytest.raises(NotImplementedError, match="Tilt writes the rotation of Box, which draws it"):
        s.to_wire()
    s.timeline = TL.Sequential(a.animate.rotate(math.pi / 2, about_point=C.ORIGIN), Tilt(box))  # the turn first
    s.to_wire()


def test_a_depth_stretch_after_a_tilt_by_a_clip_is_refused_and_a_turn_about_out_is_not() -> None:
    a = square()
    s = _scene(a)
    s.timeline = TL.Sequential(Tilt(a), a.animate.stretch(2.0, 2, about_point=C.ORIGIN))
    with pytest.raises(NotImplementedError, match="Tilt writes its rotation"):
        s.to_wire()
    s.timeline = TL.Sequential(a.animate.stretch(2.0, 2, about_point=C.ORIGIN), Tilt(a))  # the stretch first
    s.to_wire()
    s.timeline = TL.Sequential(TL.Animation(a), a.animate.rotate(0.3), a.animate.stretch(2.0, 2))
    s.to_wire()


# -- the verification's card cases (b54688f0) ----------------------------------------------------------
def test_a_layout_items_move_off_its_cards_plane_is_refused() -> None:
    from palladion.layout.containers import Flex

    sq = square()
    card = M.InWorld(Flex(sq))
    s = _scene(card)
    s.timeline = sq.animate.shift(C.OUT)
    with pytest.raises(NotImplementedError, match="off that plane"):
        s.to_wire()
    s.timeline = sq.animate.shift(C.UP)
    s.to_wire()


def test_a_members_move_after_its_card_is_moved_by_a_clip_converts() -> None:
    sq = square()
    card = M.InWorld(sq)
    s = _scene(card)
    s.timeline = TL.Sequential(card.animate.shift(C.RIGHT), sq.animate.shift(C.UP))
    s.to_wire()


def test_a_members_move_on_a_card_placed_by_an_expression_converts() -> None:
    """A vector's depth is the card's linear part's to say, never its translation's."""
    from palladion import expr as X

    sq = square()
    card = M.InWorld(sq)
    card.node.translation = (X.time(), 0.0, 0.0)
    s = _scene(card)
    s.timeline = sq.animate.shift(C.UP)
    s.to_wire()
    s.timeline = sq.animate.scale(2, about_point=C.ORIGIN)  # a point needs the whole map: not a number here
    with pytest.raises(NotImplementedError, match="cannot be proved"):
        s.to_wire()
