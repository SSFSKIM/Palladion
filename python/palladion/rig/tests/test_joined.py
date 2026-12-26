"""What a shadow is drawn from: one outline for the shapes that move as one, which lies where they do."""

from __future__ import annotations

import subprocess

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.geometry.tests.test_shapes import tool  # noqa: F401  (a fixture, for each of these tests)
from palladion.ir import schema_fb as fb
from palladion.mobject.frame import linear_of
from palladion.mobject.values import is_expr
from palladion.rig import joined
from palladion.rig.reads import as_it_begins

from .test_figure import girl
from .test_head import PLACES

PLAIN = {"fill_opacity": 1, "stroke_width": 0}


def as_written(scene, look):
    """What `look` sees of the pictures without colours of a scene, as its package is written."""
    out, settle = [], joined.settle
    with pytest.MonkeyPatch.context() as at:
        at.setattr(joined, "settle", lambda core: (settle(core), out.append(look(_pictures(core.root)))))
        scene.to_wire()
    return out[0]


def _under(node) -> list:
    return [node, *(n for c in node.children for n in _under(c))]


def _pictures(root) -> list:
    return [n for n in _under(root) if isinstance(n, N.SoftPicture) and n.tinted]


def _number(node, name) -> np.ndarray:
    return begins(np.atleast_1d(np.array(node.base(name), dtype=object)))


def begins(values) -> np.ndarray:
    return np.array([as_it_begins(v) if isinstance(v, X.Expr) else float(v) for v in values])


def lines(source) -> list:
    """The outlines of all that is filled and shown in `source` as the film begins, in its coordinates, each as the ends of its lines."""
    out, stack = [], [(source, np.eye(2), np.zeros(2))]
    while stack:
        n, M, t = stack.pop()
        if n is not source:
            if n.group_part != fb.Part.Content or isinstance(n, (N._Paint, N.Tracker)) or not _number(n, "visible")[0] or not _number(n, "opacity")[0]:
                continue
            keep = N.Group()
            for name in ("translation", "angle", "scale"):
                v = _number(n, name)
                setattr(keep, name, tuple(v) if len(v) > 1 else v[0])
            t, M = M @ _number(n, "translation")[:2] + t, M @ linear_of(keep)[:2, :2].astype(float)
        stack += [(c, M, t) for c in n.children]
        if isinstance(n, N._Path2D) and _number(n, "fill_opacity")[0]:
            points = sum(np.asarray(m, float) @ begins(v).reshape(-1, 2) for m, v in n.terms) if isinstance(n, N.LinearPath) else \
                np.asarray(n.points, float).reshape(-1, 2)
            around = joined._walked(n.verbs, points @ M.T + t, 12)
            out.append((np.vstack([q[:-1] for q in around]), np.vstack([q[1:] for q in around])))
    return out


def alike(source, outline, fine: int = 70) -> bool:
    """Whether the outline covers what the object does, looked at away from the borders of both, at `fine` places to a side."""
    one, other = lines(source), lines(outline)
    ends = np.vstack([a for a, _ in one])
    at = np.stack(np.meshgrid(*np.linspace(ends.min(0) - .1, ends.max(0) + .1, fine).T), -1).reshape(-1, 2)
    seen, clear = [], np.ones(len(at), bool)
    for shapes in (one, other):
        found = [joined._inside(at, a, b) for a, b in shapes]
        clear &= np.all([far > 2e-3 for _, far in found], axis=0)
        seen.append(np.any([inside for inside, _ in found], axis=0))
    assert clear.sum() > .2 * fine ** 2 and seen[0][clear].any() and not seen[0][clear].all()
    return bool(np.array_equal(seen[0][clear], seen[1][clear]))


def paths(outline) -> list:
    return [n for n in _under(outline) if isinstance(n, N._Path2D)]


def test_a_figure_throws_an_outline_a_limb_that_bends_as_it_does(pld_ir, tmp_path) -> None:  # noqa: F811
    g = girl()
    for side in ("left", "right"):
        at = np.array(g[f"{side} elbow"].get_center())
        g.add(P.VGroup(*(P.Circle(.12, color=P.GREEN, **PLAIN).move_to(at + (.02 * k, .1 * k, 0)) for k in range(4))), on=f"{side} arm")
    g.set_pose({"left elbow": .9, "right shoulder": -.7, "body": .3})
    s = P.Scene(fps=10)
    s.add(P.CastShadow(g, (3, 4, 0)), g)
    s.play(P.Act(g, {.5: {"left elbow": -.4}}))

    def look(pictures) -> None:
        outline, = {p.source for p in pictures}
        assert len(pictures) == 2 and outline.parent is g.node and outline.group_part == fb.Part.Source
        ways = {m._bent.how for m in g.get_family() if getattr(m, "_bent", None) is not None}
        assert len(ways) < 10 and len(paths(outline)) == len(ways) + 3  # arms, legs and the coat; two palms and the face's line
        assert alike(g.node, outline)
        own = {id(v) for m in g.get_family() if isinstance(getattr(m, "node", None), N.LinearPath) for _, values in m.node.terms for v in values}
        bent = [n for n in paths(outline) if isinstance(n, N.LinearPath)]
        assert len(bent) == len(ways) and all(any(id(v) in own for v in n.terms[-1][1]) for n in bent)

    as_written(s, look)
    assert _pictures(s.core.root) and all(p.source is g.node for p in _pictures(s.core.root)) and not any(n.type_name == "Outline" for n in _under(g.node))
    wires = [s.to_wire() for _ in range(2)]
    assert wires[0] == wires[1]
    (tmp_path / "s.wire").write_bytes(wires[0])
    subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)


def test_drawings_that_are_seen_in_turn_have_an_outline_each() -> None:
    def drawn(by: float) -> P.VGroup:
        return P.VGroup(P.Circle(.6, **PLAIN), P.Square(.8, **PLAIN).shift((.5, by, 0)), P.Square(.5, **PLAIN).shift((-.5, by, 0)))

    marks = lambda by: {"l": (-.7, by, 0), "r": (.8, by, 0), "t": (0, .6, 0)}  # noqa: E731
    d = P.Drawings({"a": drawn(0), "b": drawn(.3)}, marks={"a": marks(0), "b": marks(.3)})
    s = P.Scene(fps=10)
    s.add(d.set_shadow())
    for b in (.3, .7):
        d.set(b=b)

        def look(pictures) -> None:
            outline, = {p.source for p in pictures}
            assert len(paths(outline)) == 2 and alike(d.node, outline)
            assert sorted(float(_number(n.parent, "visible")[0]) for n in paths(outline)) == [0, 1]

        as_written(s, look)


def layer(*more) -> P.Layer:
    return P.Layer(P.Square(1, color=P.BLUE, **PLAIN), P.Circle(.5, color=P.RED, **PLAIN).shift(.5 * P.UP), *more)


def drawn_from(m, *beside, play=None) -> list | None:
    """What is drawn for the shadow of `m`; None for `m` itself."""
    s = P.Scene(fps=10)
    s.add(P.CastShadow(m, P.ORIGIN), m, *beside)
    if play is not None:
        s.play(play)

    def look(pictures):
        outline = next(p.source for p in pictures if p.source is m.node or p.source.parent is m.node)
        assert outline is m.node or alike(m.node, outline)
        return None if outline is m.node else paths(outline)

    return as_written(s, look)


def test_only_what_is_opaque_is_joined_and_what_that_covers_is_left_out() -> None:
    ring = P.Annulus(inner_radius=.6, outer_radius=.7, **PLAIN)
    clear = P.Circle(.2, color=P.GREEN, fill_opacity=.4, stroke_width=0)
    assert len(drawn_from(layer(ring))) == 1
    assert len(drawn_from(layer(clear))) == 1 and len(drawn_from(layer(clear.copy().shift(.55 * P.RIGHT)))) == 2
    lined = P.Circle(.2, color=P.GREEN, fill_opacity=1, stroke_width=4)
    assert len(drawn_from(layer(lined))) == 1
    out, line = drawn_from(layer(lined.copy().shift(.55 * P.RIGHT)))
    assert line.base("fill_opacity") == 0 and line.base("stroke_width") == lined.node.base("stroke_width")  # its fill is in the outline
    assert len(drawn_from(layer(P.Line((-2, 0, 0), (2, 0, 0), stroke_width=4)))) == 2
    assert len(drawn_from(layer(P.Square(.3, **PLAIN).set_fill(P.LinearGradient(P.RED, P.BLUE)).shift(2 * P.LEFT)))) == 1
    fades = P.LinearGradient((P.RED, 1), (P.BLUE, 0))
    assert len(drawn_from(layer(P.Square(.3, **PLAIN).set_fill(fades).shift(2 * P.LEFT)))) == 2
    hidden = P.Square(.3, **PLAIN).shift(2 * P.LEFT)
    hidden.set_opacity(0)
    assert len(drawn_from(layer(hidden))) == 1
    held = P.Layer(P.Square(.3, **PLAIN), P.Square(.2, **PLAIN).shift(.2 * P.UP)).rotate(.4).scale(1.4).shift(1.4 * P.LEFT)
    assert len(drawn_from(layer(held))) == 1


def test_what_moves_or_fades_by_itself_is_an_outline_by_itself() -> None:
    hand = P.Layer(P.Square(.3, **PLAIN), P.Circle(.2, **PLAIN).shift(.2 * P.UP)).shift(.7 * P.RIGHT)
    body, arm = drawn_from(layer(hand), play=hand.animate.shift(P.UP).rotate(.4))
    spot = P.Circle(.3, **PLAIN).shift(.7 * P.RIGHT)
    assert len(drawn_from(layer(spot), play=P.FadeOut(spot))) == 2
    cut = P.Layer(P.Square(1, **PLAIN), P.Circle(.4, **PLAIN), clip=P.Circle(.45)).shift(.9 * P.RIGHT)
    out = drawn_from(layer(cut))
    assert len(out) == 3 and [n.group_part for n in out].count(fb.Part.Clip) == 1


def test_an_object_that_has_no_outline_throws_its_own_picture() -> None:
    assert drawn_from(P.Layer(P.Square(1, **PLAIN))) is None  # it would be no less to draw
    assert drawn_from(layer(P.Text("word"))) is None
    assert drawn_from(layer(P.Layer(P.Square(1, **PLAIN), mask=P.Circle(.5, **PLAIN)))) is None
    assert drawn_from(P.Layer(P.Square(1, **PLAIN), P.Circle(.5, **PLAIN), clip=P.Circle(.6))) is None
    late = P.Square(.3, **PLAIN).shift(P.RIGHT)
    late.node.shown_frame = lambda k: k - 1
    assert drawn_from(layer(late)) is None


def built(pld_ir, tmp_path, scene, **at) -> None:  # noqa: F811
    (tmp_path / "s.wire").write_bytes(scene.to_wire(**at))
    subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)


ROUND = {"round": ((0, 0), 2, 2.6)}


def skull(height=2.6, y=0.0) -> P.VMobject:
    return P.Ellipse(width=2, height=height, color=P.RED, **PLAIN).shift((0, y, 0))


def on_a_joint(*parts) -> P.Rig:
    r = P.Rig(joints={"hips": (0, -3), "head": (0, -1)}, chains={"body": "hips head"})
    for m in parts:
        r.add(m, on="head")
    return r


#: Ways to build a head, each with how many shapes its shadow is drawn from, None: from its own.
HEADS = {
    "features alone": (lambda: P.Face(**PLACES, **ROUND), None),
    "features on a skull that is given": (lambda: P.Face(skull(), **PLACES, **ROUND), 21),  # its mouth opens down to the chin's edge, and turned far a brow comes to the cheek's
    "features on a skull that lies under them": (lambda: P.Layer(skull(), P.Circle(.3, **PLAIN).shift(1.2 * P.UP), P.Face(**PLACES, **ROUND)), 33),
    "something before the features": (lambda: P.Face(**PLACES, **ROUND).add(P.Circle(1, **PLAIN), over=1.05), None),
    "eyes that stand out of a low head": (lambda: P.Face(skull(1.4, -.6), **PLACES, **ROUND), 29),
    "seen from the side": (lambda: P.Face(skull(), eyes={"right": PLACES["eyes"]["right"]}, brows={"right": PLACES["brows"]["right"]}, mouth=[(.6, -.5), (.75, -.52), (.88, -.5)], view=1.57, **ROUND), None),
    "on a joint, on a skull that is given": (lambda: on_a_joint(P.Face(skull(), **PLACES, **ROUND)), 21),
    "on a joint, over a skull": (lambda: on_a_joint(skull(), P.Circle(.3, **PLAIN).shift(1.2 * P.UP), P.Face(**PLACES, **ROUND)), None),
}


@pytest.mark.parametrize("how", ["under it", "on a wall"])
@pytest.mark.parametrize("build", HEADS)
def test_a_face_that_acts_throws_the_shadow_that_it_shows(build, how, pld_ir, tmp_path) -> None:  # noqa: F811
    make, count = HEADS[build]
    for said in ({}, {"blink": 1.0}, {"mouth": "wail", "turn": .4, "brows": "up"}):
        m = make()
        face = next(h for h in m.get_family() if isinstance(h, P.Face))
        face.set(**said)
        s = P.Scene(fps=10)
        s.add(*((m.set_shadow(),) if how == "under it" else (P.CastShadow(m, (3, 4, 0)), m)))

        def look(pictures) -> int | None:
            outline, = {p.source for p in pictures}
            assert outline is m.node or alike(m.node, outline, 45), said
            return None if outline is m.node else len(paths(outline))

        assert as_written(s, look) == count
    s.play(face.animate.set("happy", turn=-.2))
    for at in ({}, {"at": 0}, {"at": .5}):  # all that the shadow is bent by is on the scene
        built(pld_ir, tmp_path, s, **at)


def test_what_fades_as_one_does_so_in_its_shadow() -> None:
    hand = P.Layer(P.Square(.6, **PLAIN), P.Layer(P.Circle(.4, **PLAIN), clip=P.Circle(.35))).shift(.9 * P.RIGHT)
    both = P.VGroup(P.Square(.4, **PLAIN), P.Circle(.3, **PLAIN)).shift(.9 * P.LEFT)
    for part, one in ((hand, True), (both, False)):
        held = [n.parent for n in drawn_from(layer(part), play=P.FadeOut(part))]
        for n in held:  # and what holds that
            held.extend(() if n.parent is None else (n.parent,))
        groups = {id(n): n for n in held if is_expr(n.base("opacity"))}
        assert [g.isolate for g in groups.values()] == ([True] if one else [False, False]), part
    s = P.Scene()
    held = layer(P.VGroup(P.Square(.4, **PLAIN), P.Circle(.3, **PLAIN)).shift(P.LEFT))
    s.add(P.CastShadow(held, P.ORIGIN), held)
    assert as_written(s, lambda pictures: [n for n in _under(pictures[0].source) if n.isolate]) == []  # what never fades needs no picture of its own


@pytest.mark.parametrize("stretch", [(.1, .1), (.1, .4), (1, 1), (6, 6)], ids=str)
@pytest.mark.parametrize("held", ["as it is", "in a layer", "in one turned"])
def test_a_line_that_sticks_out_does_so_at_every_size(stretch, held) -> None:
    """A line stays as wide in the scene as it is, whatever size its path is drawn in: here .05 to each side."""
    for gap in (.02, .08, .4):
        ball = P.Circle(1, fill_opacity=1, stroke_width=10)
        ball.node.join = fb.LineJoin.Round
        inner = P.Layer(P.Square(2 + 2 * gap / min(stretch), **PLAIN), ball)
        inner.scale(1).stretch(stretch[0], 0).stretch(stretch[1], 1)
        m = inner if held == "as it is" else P.Layer(inner.rotate(.5 * (held == "in one turned")), P.Square(.1, **PLAIN).shift(9 * P.RIGHT))
        kept = any(n.base("stroke_width") for n in drawn_from(m))
        assert kept == (gap < .075) or kept and stretch[0] != stretch[1], gap
