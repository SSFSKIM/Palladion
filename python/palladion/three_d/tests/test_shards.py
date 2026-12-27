"""Things in pieces: they look as the thing did, and hold together in a P.Loose until they are hit."""

import numpy as np
import pytest

import palladion as P
from palladion.core import Surface


def nodes(shards):
    out = []
    for s in shards.submobjects:
        stack = [s.node]
        while stack:
            n = stack.pop()
            stack += n.children
            if isinstance(n, Surface):
                out.append((s, n))
    return out


def volume(p, f):
    t = p.reshape(-1, 3)[f.reshape(-1, 3)]
    return float(np.einsum("ij,ij->i", t[:, 0], np.cross(t[:, 1], t[:, 2])).sum() / 6)


def bowl():
    return P.SolidOfRevolution([(0, 0), (.06, 0), (.1, .08), (.094, .08), (.056, .006), (0, .006)])


@pytest.mark.parametrize("thing, full", [(lambda: P.Box(1, 2, .5), 1.), (lambda: P.Sphere(radius=.5), .5236), (lambda: P.Cylinder(radius=.2, height=1), .1257)])
def test_the_pieces_fill_what_the_thing_did_and_look_as_it(thing, full):
    a = thing()
    a.set_color("#884422")
    a.shift((3, 1, 0))
    shards = P.Shards(a, 20, seed=3)
    assert 12 <= len(shards) <= 40
    all_ = nodes(shards)
    assert sum(volume(*n.mesh[:2]) for _, n in all_) == pytest.approx(full, rel=.02)
    skins = [n for _, n in all_ if n.type_name != "Break"]
    assert all(tuple(n.base("base_color")) == tuple(a.node.base("base_color")) for n in skins)
    assert np.allclose(shards.get_center(), (3, 1, 0), atol=2e-3)
    assert shards.width == pytest.approx(a.width, rel=1e-3)


def test_each_thing_has_the_places_that_it_shares_with_those_beside_it():
    shards = P.Shards(P.Box(1, 1, 1), 12, rough=0)
    for s in shards:
        for q in s.breaks:
            assert q.other in shards.submobjects and q.area > 0 and np.linalg.norm(q.way) == pytest.approx(1)
            a, b = (np.mean([n.mesh[0].reshape(-1, 3).mean(0) for t, n in nodes(shards) if t is of], 0) for of in (s, q.other))
            assert (a - b) @ np.array(q.way) > 0
    many = {id(s): 0 for s in shards}
    for s in shards:
        for q in s.breaks:
            many[id(s)] += 1
            many[id(q.other)] += 1
    assert min(many.values()) >= 2


def test_they_are_small_where_it_is_hit():
    shards = P.Shards(P.Box(2, 2, .02), 80, at=(-1, -1, 0))
    size = {id(s): abs(sum(volume(*n.mesh[:2]) for t, n in nodes(shards) if t is s)) for s in shards}
    near = [size[id(s)] for s in shards if np.linalg.norm(s.get_center()[:2] + 1) < .5]
    far = [size[id(s)] for s in shards if np.linalg.norm(s.get_center()[:2] + 1) > 1.7]
    assert np.median(near) * 4 < np.median(far)


def test_a_turned_solid_of_several_sides_is_one():
    shards = P.Shards(bowl(), 30)
    assert len(shards) >= 25
    assert sum(volume(*n.mesh[:2]) for _, n in nodes(shards)) > 0


def test_what_can_not_break_is_refused():
    from palladion.ir.diagnostics import DiagnosticError

    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)])
    for make, says in ((lambda: P.Shards(sheet), "rim"), (lambda: P.Shards(P.Box(1, 1, 1), 1), "count"), (lambda: P.Shards(P.Group(P.Box(1, 1, 1))), "group"), (lambda: P.Shards(P.Box(1, 1, 1), at=(1, 2)), "place"), (lambda: P.Shards(P.Box(1, 1, 1), rough=2), "rough")):
        with pytest.raises(DiagnosticError, match=says):
            make()


def test_a_run_has_a_joint_for_each_break():
    a, b = P.Shards(P.Box(.2, .2, .2), 8), P.Shards(P.Box(.2, .2, .2), 8, holds=3)
    b.shift((1, 0, 0))
    loose = P.Loose(a, b, kind={a: "glass", b: "stone"})
    joints = loose._run.joints
    assert len(joints) == sum(len(s.breaks) for g in (a, b) for s in g)
    assert {q.knock for q in joints} == {1.2, 3.}
    assert len(P.Loose(P.Shards(P.Box(1, 1, 1), 8, holds=0))._run.joints) == 0
    assert {q.knock for q in P.Loose(P.Shards(P.Box(1, 1, 1), 8, holds=float("inf")))._run.joints} == {0.}


def test_a_thing_is_cut_once(tmp_path, monkeypatch):
    from palladion.results import store
    from palladion.three_d import shards

    monkeypatch.setattr("palladion.results._stores", {})
    monkeypatch.setattr("palladion.results._store", lambda f=None: store.Store(tmp_path / "results"))
    cut, real = [], shards.shatter
    monkeypatch.setattr(shards, "shatter", lambda *a: cut.append(1) or real(*a))
    first, again, other = (P.Shards(P.Cube(.4), 6, seed=s) for s in (1, 1, 2))
    assert len(cut) == 2 and len(first) == len(again)
    a, b = (np.concatenate([np.asarray(m.node.children[0].mesh[0]) for m in s]) for s in (first, again))
    assert a.tobytes() == b.tobytes()
