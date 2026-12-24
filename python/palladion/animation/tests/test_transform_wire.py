"""What a `Transform` leaves of its three objects: the source and the targets of a chain, exported again and again."""

import numpy as np
import pytest

import palladion as P

from . import golden


def _film(pld_ir, tmp, a, b, *plays, name="film"):
    s = P.Scene(fps=30)
    s.add(a, b)
    s.timeline = P.Sequential(*plays, P.Wait(1 / 30))
    return golden.Evaluated(pld_ir, s, tmp, name=name)


@pytest.mark.parametrize("sequence", [P.Sequential, P.Succession])
def test_an_export_does_not_change_the_objects(sequence):
    scene = P.Scene(fps=30)
    a, b, c = P.Circle(), P.Triangle(), P.Square()
    node = a.node
    scene.add(a)
    scene.timeline = sequence(P.Transform(a, b), P.Transform(a, c))

    def export():  # nodes created in a plan record this site in the wire
        return scene.to_wire()

    wire = export()
    assert a.node is node and a.family_nodes() == [node]
    assert b.node.parent is None and c.node.parent is None
    assert export() == wire


def test_an_object_that_is_its_own_target_stays_as_it_is(pld_ir, tmp_path):
    a = P.Square(key="a")
    ev = _film(pld_ir, tmp_path, a, P.Dot(), P.Transform(a, P.Circle().shift(P.RIGHT), run_time=.1),
               P.Transform(a, a, run_time=.1))
    for f in range(4, 7):
        np.testing.assert_allclose(ev.points("a", f), ev.points("a", 3), atol=golden.TOL)
        assert ev.style("a", f).tolist() == ev.style("a", 3).tolist()


@pytest.mark.parametrize("change", [lambda m: m.animate.shift(P.UP), lambda m: m.animate.set_stroke(P.RED, width=9)],
                         ids=["moved", "painted"])
def test_a_target_is_taken_as_it_stands_when_the_change_begins(change, pld_ir, tmp_path):
    """One that a play changes meanwhile gives what it was at the start (Manim copies it there); after that
    play, what the play left."""
    def film(order, name, changed=change):
        a, b = P.VGroup(P.Circle(key="a"), P.Square()), P.VGroup(P.Triangle(key="b"), P.Square()).shift(2 * P.RIGHT)
        plays = order(changed(b), P.Transform(a, b)) if order else P.Transform(a, b)
        return _film(pld_ir, tmp_path, a, b, plays, name=name)

    still, beside, after = film(None, "still"), film(P.Parallel, "beside"), film(P.Sequential, "after")
    for f in range(31):
        np.testing.assert_allclose(beside.points("a", f), still.points("a", f), atol=golden.TOL)
        np.testing.assert_allclose(beside.style("a", f), still.style("a", f), atol=golden.TOL)
    for got, want in ((beside, still), (after, after)):  # what it has become, and the target it had
        assert golden.drawn_apart(got.points("a", -1).reshape(-1, 4, 3), want.points("b", -1).reshape(-1, 4, 3),
                                  golden.TOL) <= golden.TOL
        np.testing.assert_allclose(got.style("a", -1), want.style("b", -1), atol=golden.TOL)
