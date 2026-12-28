"""Soft edges: what an author says of one, where its places come to lie, and what the package has of it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject.tests.test_cast_shadow import AT, ev
from palladion.paint import edge as E
from palladion.paint.grain import grains


def written(scene) -> dict:
    """The package's nodes by kind."""
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    out = {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        out.setdefault(n.KindType(), []).append(n)
    return out


def made(shape):
    E._made(shape.node)
    return shape.node.edge


def test_an_edge_goes_with_its_shape() -> None:
    scene = P.Scene()
    leaf, sky = P.Circle(1, color=P.GREEN, fill_opacity=1).set_edge(.3), P.Square(2, fill_opacity=1)
    sky.set_fill(P.LinearGradient(P.RED, P.BLUE)).set_edge(.5, grain=.6)
    twin = leaf.copy().shift(P.RIGHT)
    plain = P.VGroup(P.Circle(1).set_edge(.2), P.Line()).set_edge(None)
    scene.add(leaf, sky, twin, plain)
    scene.play(leaf.edge.soft.animate.set_value(.5), P.FadeIn(P.Circle(.2, fill_opacity=1).set_edge(.1)))
    got, K = written(scene), fb.NodeKind
    assert len(got[K.Edge]) == 4 and K.EdgePlace not in got and len(got[K.ImagePaint]) == 1
    assert leaf.node.edge is None and scene.to_wire() == scene.to_wire()  # what is written is not the script's
    with pytest.raises(AttributeError, match="has no edge of its own"):
        plain.edge  # noqa: B018
    assert not hasattr(plain, "edge")  # and a probe finds none
    with pytest.raises(AttributeError, match="has no light of its own"):
        plain.light  # noqa: B018


def test_its_places_lie_in_the_box_it_was_said_in() -> None:
    two = P.VGroup(P.Square(2, fill_opacity=1), P.Square(2, fill_opacity=1).shift(4 * P.RIGHT))
    two.set_edge([(P.LEFT, 0), (P.UR, .3)])
    first, second = (made(m) for m in two)
    at = lambda e, k: np.array([float(v) for v in e.children[k].base("translation")[:2]])  # noqa: E731
    assert np.allclose(at(first, 0), (-1, 0)) and np.allclose(at(first, 1), (5, 1))
    assert np.allclose(at(second, 1) + two[1].node.base("translation")[:2], (5, 1))
    assert [float(c.base("soft")) for c in first.children] == [0, .3]


def test_a_thing_it_softens_by_counts_by_its_place_on_their_card() -> None:
    def place(*card) -> list[float]:
        thing, leaf = P.Dot((1.5, .5, 0)), P.Square(2, fill_opacity=1).shift(P.RIGHT)
        AT[id(thing.node)] = thing
        leaf.set_edge([(thing, 0), (P.LEFT, .3)])
        for how in card:
            how(P.InWorld(thing, leaf))
        return [ev(v) for v in made(leaf).children[0].base("translation")[:2]]

    assert np.allclose(place(), (1.5, .5))
    assert np.allclose(place(lambda c: c.scale(2).rotate(P.PI / 2, axis=P.RIGHT).shift((3, 1, 2))), (1.5, .5))


def test_it_grows_with_its_shape() -> None:
    big = P.Circle(1, fill_opacity=1).set_edge([(P.LEFT, .1), (P.RIGHT, .3)]).scale(2).shift(P.UP)
    edge, node = made(big), big.node
    size, up = float(node.base("scale")[0]), node.base("translation")[:2]
    wide = float(edge.base("soft").args[-1].value)  # of the tracker's own number
    assert np.isclose(wide * size, 2)
    assert np.allclose(np.multiply(edge.children[1].base("translation")[:2], size) + up, (2, 1))


def test_colours_go_out_as_the_edge_does() -> None:
    faded = E._colors({0: P.WHITE, .4: "#d9b48f"})
    assert [at for at, _, _ in faded] == [k / 10 for k in range(11)]
    assert np.allclose([a for _, _, a in faded], [E._share(k / 10) for k in range(11)])
    assert np.isclose(E._share(0), 1) and np.isclose(E._share(.5), .5) and E._share(1) == 0
    assert np.allclose(faded[2][1], (np.array(faded[0][1]) + faded[4][1]) / 2)
    assert [a for _, _, a in E._colors({0: P.WHITE, .5: (P.RED, 0)})] == [1, 0]
    assert [round(a, 2) for _, _, a in E._colors({0: P.WHITE, .5: "#ff000033"})] == [1, .2]


def test_a_grain_is_even_and_has_no_seam() -> None:
    g = grains()[..., 0].astype(float)
    assert np.unique(np.bincount(g.astype(int).reshape(-1), minlength=256)).tolist() == [1024]
    across = np.abs(np.diff(g, axis=1)).mean()
    assert abs(np.abs(g[:, 0] - g[:, -1]).mean() / across - 1) < .2


def test_what_an_edge_is_not() -> None:
    for soft, what in ((-1, "from 0"), ([], "pairs of a place"), ([P.LEFT], "a place of an edge is a pair")):
        with pytest.raises((TypeError, ValueError), match=what):
            P.Square(fill_opacity=1).set_edge(soft)
    with pytest.raises(ValueError, match="from 0, none, to 1"):
        P.Square().set_edge(.1, grain=2)
    with pytest.raises(TypeError, match="colors= is a dict"):
        P.Square().set_edge(.1, colors=P.RED)
    with pytest.raises(NotImplementedError, match="blur a text"):
        P.Text("a").set_edge(.1)
    with pytest.raises(NotImplementedError, match="edge.soft.animate"):
        P.Square().animate.set_edge(.1)
    scene, a = P.Scene(), P.Square(fill_opacity=1).set_edge(.1)
    scene.add(a)
    scene.play(P.Transform(a, P.Circle(fill_opacity=1)))
    with pytest.raises(Exception, match="does not turn into one without it"):
        scene.to_wire()


def test_a_place_follows_an_object() -> None:
    scene, dot, leaf = P.Scene(), P.Dot((2, 1, 0)), P.Square(2, fill_opacity=1)
    leaf.set_edge([(dot, 0), (P.LEFT, .4)])
    scene.add(leaf, dot)
    scene.play(dot.animate.shift(P.LEFT))
    assert len(written(scene)[fb.NodeKind.EdgePlace]) == 2
    assert any(isinstance(v, P.expr.Expr) for v in made(leaf).children[0].base("translation"))
    assert isinstance(leaf.node.children[-1], N.Edge)
    pair, alone = P.VGroup(P.Square(fill_opacity=1), P.Dot()), P.Square(fill_opacity=1).set_edge([(dot, 0), (P.LEFT, 1)])
    pair[0].set_edge([(pair[1], 0), (P.LEFT, .4)])
    twin = pair.copy()
    assert twin[0].node.edged.places[0][0] is twin[1] and alone.copy().node.edged.places[0][0] is dot
    assert twin[0].node.edged.said is pair[0].node.edged.said
