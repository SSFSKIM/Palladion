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
    by = {id(s.node): s for s in shards}
    for s in shards:
        for q in s.breaks:
            assert id(q.other) in by and q.area > 0 and np.linalg.norm(q.way) == pytest.approx(1)
            a, b = (np.mean([n.mesh[0].reshape(-1, 3).mean(0) for t, n in nodes(shards) if t is of], 0) for of in (s, by[id(q.other)]))
            assert (a - b) @ np.array(q.way) > 0
    many = {id(s.node): 0 for s in shards}
    for s in shards:
        for q in s.breaks:
            many[id(s.node)] += 1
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
    assert len(cut) == 2 and len(first) == len(again) and len(list((tmp_path / "shards").iterdir())) == 2
    a, b = (np.concatenate([np.asarray(m.node.children[0].mesh[0]) for m in s]) for s in (first, again))
    assert a.tobytes() == b.tobytes()


def test_what_is_kept_of_cutting_has_an_end(tmp_path, monkeypatch):
    from palladion.results import store

    monkeypatch.setattr("palladion.results._store", lambda f=None, s=store.Store(tmp_path / "results"): s)
    P.Shards(P.Cube(.4), 6)
    (one,) = (tmp_path / "shards").iterdir()
    monkeypatch.setenv("PALLADION_RESULTS_GB", str(1e-9 * 4 * 2.5 * one.stat().st_size))
    for seed in range(1, 6):
        P.Shards(P.Cube(.4), 6, seed=seed)
    assert 1 <= len(list((tmp_path / "shards").iterdir())) <= 3


def test_a_copy_is_glued_to_itself():
    a = P.Shards(P.Box(.2, .2, .2), 8, holds=3)
    b, many = a.copy().shift((1, 0, 0)), sum(len(s.breaks) for s in a)
    joints = P.Loose(a, b)._run.joints
    of = {id(s.node): k for k, g in enumerate((a, b)) for s in g}
    assert len(joints) == 2 * many and all(of[id(q.a)] == of[id(q.b)] for q in joints) and sum(of[id(q.a)] for q in joints) == many
    assert {q.knock for q in joints} == {3.}
    c = P.Shards(P.Box(.2, .2, .2), 8)  # one piece's copy is glued to nothing
    assert len(P.Loose(c, c[0].copy().shift((1, 0, 0)))._run.joints) == many


def test_a_copy_after_a_play_is_glued_to_itself():
    scene, a = P.Scene(), P.Shards(P.Box(.2, .2, .2), 8)
    scene.play(a.animate.shift((0, 0, 1)))
    b = a.copy()
    joints, of = P.Loose(b)._run.joints, {id(s.node) for s in b}
    assert len(joints) == sum(len(s.breaks) for s in a) and all(id(q.a) in of and id(q.b) in of for q in joints)


def test_the_pieces_themselves_know_how_much_they_bear():
    vase = P.Shards(P.Box(.2, .2, .2), 8, holds=3)
    assert {q.knock for q in P.Loose(*vase, kind="glass")._run.joints} == {3.}


def skins(shards):
    return [n for _, n in nodes(shards) if n.type_name != "Break"]


@pytest.mark.parametrize("scale", [(1, 1, 1), (-1, 1, 1), (2, -1, .5), (-1, -1, -1)])
@pytest.mark.parametrize("inward", [False, True])
def test_a_mirrored_or_a_turned_in_skin_looks_out(scale, inward):
    rng = np.random.default_rng(1)
    ball = P.Sphere(radius=1).node
    p, f = ball.mesh[0].reshape(-1, 3), ball.mesh[1].reshape(-1, 3)
    n = p / np.linalg.norm(p, axis=1, keepdims=True)
    along = np.cross(n, rng.normal(size=3))
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    turned = -1 if inward else 1
    node = Surface(positions=p, indices=f[:, ::-1] if inward else f, normals=turned * n, uvs=p[:, :2], tangents=np.column_stack([along, np.ones(len(p))]))
    from palladion.three_d.coloring import SurfaceHandle
    m = SurfaceHandle(node)
    node.scale = scale
    for new in skins(P.Shards(m, 6, rough=0)):
        q, t, k, a = (np.asarray(v).reshape(-1, w) for v, w in ((new.mesh[0], 3), (new.mesh[1], 3), (new.mesh[2], 3), (new.tangents, 4)))
        out = q / np.array(scale) ** 2
        out /= np.linalg.norm(out, axis=1, keepdims=True)
        assert (k * out).sum(1).min() > .99
        face = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
        assert (face * out[t[:, 0]]).sum(1).min() > -1e-9
        # The picture's second way, on the thing as it was, and taken along.
        at = q / np.array(scale)
        n0 = at / np.linalg.norm(at, axis=1, keepdims=True)
        t0 = a[:, :3] / np.array(scale)
        t0 -= n0 * (t0 * n0).sum(1, keepdims=True)
        second = np.cross(turned * n0, t0) * np.array(scale)
        assert (np.cross(k, a[:, :3]) * a[:, 3:] * second).sum(1).min() > 0


def test_a_part_that_is_turned_in_and_a_small_one_are_there():
    from palladion.ir.diagnostics import DiagnosticError
    one = P.Cube(1).node.mesh
    p, f = np.asarray(one[0], float).reshape(-1, 3), np.asarray(one[1]).reshape(-1, 3)
    n, p = len(p), p / np.ptp(p, 0)
    a, b, c = p, .5 * p, .0005 * p
    full = [abs(volume(q, f)) for q in (a, b, c)]
    m = P.Mesh(np.concatenate([a, b + (3, 0, 0), c + (6, 0, 0)]), np.concatenate([f, f[:, ::-1] + n, f + 2 * n]))
    shards = P.Shards(m, 8)
    each = [sum(volume(*q.mesh[:2]) for t, q in nodes(shards) if t is s) for s in shards]
    assert min(each) > 0 and sum(each) == pytest.approx(sum(full), rel=1e-3) and min(each) == pytest.approx(full[2], rel=1e-6)
    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 1)])
    with pytest.raises(DiagnosticError, match="nothing between"):
        P.Shards(sheet, 4)


def ball(u, v):
    return (P.expr.cos(6.283185307179586 * u) * P.expr.sin(3.141592653589793 * v), -P.expr.sin(6.283185307179586 * u) * P.expr.sin(3.141592653589793 * v), P.expr.cos(3.141592653589793 * v))


def test_what_colours_a_skin_by_a_number_colours_the_pieces_so():
    from palladion.ir.diagnostics import DiagnosticError

    a = P.ParametricSurface(ball, color_by=lambda u, v: u * v, lines=False, resolution=24).scale(.5).rotate(.3).shift((1, 0, 0))
    tall = P.Sphere(radius=1, color_by="height") if "color_by" in P.Sphere.__init__.__kwdefaults__ else P.Mesh(P.Sphere(radius=1).node.mesh[0].reshape(-1, 3), P.Sphere(radius=1).node.mesh[1].reshape(-1, 3), color_by="height")
    tall.scale(3)
    given = P.Mesh(tall.node.mesh[0].reshape(-1, 3), tall.node.mesh[1].reshape(-1, 3), color_by="x", color_range=(-2, 2)).scale(2)
    for thing, number, runs in ((a, None, None), (tall, lambda p: p[:, 2] / 3, None), (given, lambda p: p[:, 0] / 2, (-2, 2))):
        got = skins(P.Shards(thing, 8, rough=0))
        assert {n.color_by.value for n in got} == {"vertex"} and len({n.color_by.range for n in got}) == 1 and got[0].color_by.stops == thing.node.color_by.stops
        low, high = got[0].color_by.range
        assert low < high and (runs is None or (low, high) == runs)
        for n in got:
            p = n.mesh[0].reshape(-1, 3)
            assert len(n.values) == len(p)
            if number is not None:
                assert np.allclose(n.values, number(p), atol=1e-6)
            else:  # u times v of where it lies on the ball
                u, v = (np.arctan2(-p[:, 1], p[:, 0]) / 6.283185307179586) % 1, np.arccos(np.clip(p[:, 2] / np.linalg.norm(p, axis=1), -1, 1)) / 3.141592653589793
                clear = (u > .05) & (u < .95) & (v > .1) & (v < .9)
                assert np.abs(n.values - u * v)[clear].max() < .03
    value = P.ValueTracker(1)
    for thing, says in ((P.ParametricSurface(ball, color_by=lambda u, v: u * value.value, lines=False), "color_by="), (P.ParametricSurface(ball), "lines=False")):
        with pytest.raises(DiagnosticError, match=says):
            P.Shards(thing, 8)


def test_the_colours_run_over_what_the_engine_finds():
    """As cpp/eval/src/color_range.cpp has it: three hundredths of the surface lie below, and above."""
    from palladion.three_d.shards import _runs_over
    flat = P.ParametricSurface(lambda u, v: (u, v, u * u), color_by="height", lines=False, resolution=32).node
    from palladion.three_d.coloring import grid_points
    assert _runs_over(flat, grid_points(flat), None) == (1 / 32**2, 1)  # of 33 columns the first is less than that, and the last more
    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 2)], [(0, 2, 1), (0, 1, 3), (1, 2, 3), (2, 0, 3)], color_by="height").node
    assert _runs_over(sheet, sheet.mesh[0].reshape(-1, 3), None) == (0, 2)


def test_a_material_that_goes_by_the_place_on_the_thing(tmp_path):
    from palladion.ir.diagnostics import DiagnosticError
    (tmp_path / "a.slang").write_text("struct Vein : ISurfaceMaterial {\n struct Params { float grain; };\n static const uint reads = 0;\n"
                                      " static Material eval(Params p, MaterialPoint at) { return metalRough(float3(sin(at.own.x * p.grain)), 0.0, 0.25); }\n};\n")
    vein = P.ShaderMaterial(str(tmp_path / "a.slang"), "Vein", grain=3.)
    with pytest.raises(DiagnosticError, match="at.own"):
        P.Shards(P.Sphere(radius=2, material=vein), 8)
