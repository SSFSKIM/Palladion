"""How deep a place lies in a solid: formulas against triangles, which cpp/eval/tests/depth_test.cpp asks in turn."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir import builder
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import depth
from palladion.three_d.coloring import NotClosedWarning

from .test_model import robot  # noqa: F401

compiled_depth = pytest.mark.skipif(builder.compiled("body_depth") is None, reason="no compiled depth queries built")


def places(size=2.0, n=400, seed=3) -> np.ndarray:
    return np.random.default_rng(seed).uniform(-size, size, (n, 3))


def by_triangles(solid) -> np.ndarray:
    """The solid's own triangles, in metres, asked for the same places as its formula."""
    p, t = solid.node.mesh[:2]
    corners = (p.reshape(-1, 3) * [float(v) for v in solid._made[2]])[t.reshape(-1, 3)]
    kept = depth.builder.compiled("body_depth")(np.ascontiguousarray(corners))
    return lambda p: np.frombuffer(depth.builder.compiled("depths")(kept, p))


@pytest.mark.parametrize("solid", [
    P.Box(3, 2, 1), P.Box(3, 2, 1, bevel=.3), P.Cube(2), P.Sphere(radius=1.4), P.Cylinder(1.2, 2.5), P.Cylinder(1.2, 2.5, bevel=.4), P.Cylinder(.3, 3, direction=P.RIGHT),
    P.Cone(1.3, 2.2), P.Cone(.5, 3), P.Torus(1.3, .5), P.Line3D(P.ORIGIN, 1.7 * P.OUT, thickness=.4)], ids=lambda s: repr(s)[:24])
@compiled_depth
def test_the_formula_of_a_solid_is_what_its_triangles_say(solid):
    p = places()
    said, of = solid.depth_at(*p.T), by_triangles(solid)(p)
    # A round side's polygon lies within about 1/800 of it.
    assert abs(said - of).max() < .004
    assert (said > 0).any() and (said < 0).any()


def test_a_place_is_measured_in_metres_whatever_is_done_to_the_solid_later():
    box = P.Box(4, 2, 1)
    assert box.depth_at(0, 0, 0) == .5 and box.depth_at(1.9, 0, 0) == pytest.approx(.1) and box.depth_at(5, 0, 0) == -3
    assert box.depth_at(5, 4, 0) == pytest.approx(-math.hypot(3, 3))
    box.shift(3 * P.RIGHT).scale(2).rotate(1)
    assert box.depth_at(0, 0, 0) == .5 and box.copy().depth_at(0, 0, 0) == .5
    d = box.depth_at(np.array([0, 1.9]), 0, np.array([[0.], [.4]]))
    assert d.shape == (2, 2) and d == pytest.approx(np.array([[.5, .1], [.1, .1]]))


def test_it_follows_values_and_stands_in_formulas():
    r = P.ValueTracker(1.5)
    ball = P.Sphere(radius=r.value)
    d = ball.depth_at(0, X.time(), 1)
    assert isinstance(d, X.Expr) and any(e.op == X.Op.Read for e in X.leaves(d))
    many = P.Box(r.value, 1, 1).depth_at(np.array([0., .2]), 0, 0)
    assert many.shape == (2,) and all(isinstance(d, X.Expr) for d in many)
    x, y, z = (X.param(k) for k in range(3))
    for solid in (P.Box(3, 2, 1, bevel=.1), P.Cylinder(1, 2), P.Cone(1, 2), P.Torus(2, .5)):
        said = solid.depth_at(x, y, z)
        for p in places(n=20):
            assert float(X.substitute([said], dict(enumerate(map(X.const, p))))[0]) == pytest.approx(solid.depth_at(*p), abs=1e-12)


@compiled_depth
def test_shapes_of_several_surfaces_and_of_formulas():
    eight = P.Octahedron(edge_length=math.sqrt(2))  # its corners are 1 from the middle
    assert eight.depth_at(0, 0, 0) == pytest.approx(1 / math.sqrt(3))
    with pytest.raises(DiagnosticError, match="one of 8 surfaces"):
        eight.faces.submobjects[0].depth_at(0, 0, 0)
    post = P.Extrusion(P.Square(2), 3)
    assert post.depth_at(0, 0, .25) == pytest.approx(.25) and post.depth_at(.5, 0, 1.5) == pytest.approx(.5)
    vase = P.SolidOfRevolution([(0, 0), (1, 0), (1, 2), (0, 2)])
    assert vase.depth_at(.8, 0, 1) == pytest.approx(.2, abs=1e-3)
    egg = P.ParametricSurface(lambda u, v: (np.cos(u) * np.sin(v), np.sin(u) * np.sin(v), -2 * np.cos(v)), u_range=(0, P.TAU), v_range=(0, P.PI),
                              resolution=(64, 32), closed=True)
    assert egg.depth_at(0, 0, 1.9) == pytest.approx(.1, abs=.01) and egg.depth_at(0, 0, 2.5) == pytest.approx(-.5, abs=.01)
    rod = P.Arrow3D(P.LEFT, P.RIGHT, thickness=.1, height=.5, base_radius=.25)
    assert rod.depth_at(-.5, 0, 0) == pytest.approx(.1, abs=1e-3) and rod.depth_at(0, .3, 0) == pytest.approx(-.2, abs=1e-3)
    assert rod.depth_at(.499, 0, 0) == pytest.approx(.1, abs=2e-3)  # where the rod stands on the cone's foot is no skin
    wide = P.Torus(.5, 1)  # whose tube runs through itself round the axis
    p = places(1.6)
    assert (wide.depth_at(*p.T) == by_triangles(wide)(p)).all() and wide.depth_at(0, 0, 1.2) < 0 < wide.depth_at(.9, 0, 0)


@compiled_depth
def test_a_model_is_one_space_with_its_height_counted(robot):
    own, large = robot(), robot(height=6)  # which is 3 high in its file
    middle = np.array(own["head"].get_center(), float)
    assert own.depth_at(*middle) == pytest.approx(.25) and own["head"].depth_at(*middle) == pytest.approx(.25)
    at = places(3) + (1, 0, 1)
    said = own.depth_at(*at.T)
    assert large.depth_at(*(2 * at).T) == pytest.approx(2 * said) and (said > 0).any()
    assert own["left arm/hand"].depth_at(*own["left arm/hand"].get_center()) == pytest.approx(1)
    own["head"].shift(5 * P.UP).scale(3)
    assert own.depth_at(*at.T) == pytest.approx(said) and own.copy()["head"].depth_at(*middle) == pytest.approx(.25)


@compiled_depth
def test_a_part_that_bounds_nothing_is_named(robot):
    r = robot(lambda m: m.doc["nodes"][0]["children"].append(m.add("nodes", name="leaf", mesh=m.triangle())))
    with pytest.warns(NotClosedWarning, match="'leaf' bound no solid"):
        assert r.depth_at(.5, -.5, .5) == pytest.approx(.5)


def test_what_has_no_depth_says_what_to_write():
    for sheet in (P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]), P.Cone(show_base=False)):
        with pytest.raises(DiagnosticError, match="closed=True"):
            sheet.depth_at(0, 0, 0)
    with pytest.raises(DiagnosticError, match="array of places"):
        P.Extrusion(P.Square(2), 3).depth_at(X.time(), 0, 0)
    with pytest.raises(DiagnosticError, match="one size only"):
        P.Extrusion(P.Square(2), P.ValueTracker(1).value).depth_at(0, 0, 0)
    with pytest.raises(DiagnosticError, match="no closed solid"):
        P.HalfSpace(P.RIGHT).depth_at(0, 0, 0)
    with pytest.raises(DiagnosticError, match="one size only"):
        P.Arrow3D(P.LEFT, P.RIGHT * P.ValueTracker(1).value).depth_at(0, 0, 0)


@compiled_depth
def test_depth_at_an_unknown_place_is_unknown():
    assert math.isnan(P.Octahedron().depth_at(float("nan"), 0, 0))
