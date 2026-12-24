"""Bodies with flat faces: closed, regular, their parts by name, and what they refuse."""

import itertools

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import quaternion_matrix


def drawn(face) -> np.ndarray:
    node = face.node
    return node.mesh[0].reshape(-1, 3) * node.scale @ quaternion_matrix(node.rotation).T + node.translation


def volume(body) -> float:
    """By its faces turned outwards, for a convex one round the origin."""
    total = 0.0
    for face in body.faces:
        p, t = drawn(face), face.node.mesh[1].reshape(-1, 3)
        total += np.abs(np.einsum("ij,ij->i", p[t[:, 0]], np.cross(p[t[:, 1]], p[t[:, 2]]))).sum() / 6
    return total


PLATONIC = {  # faces, edges, corners, volume at edge 1
    P.Tetrahedron: (4, 6, 4, 1 / (6 * 2**.5)), P.Octahedron: (8, 12, 6, 2**.5 / 3),
    P.Dodecahedron: (12, 30, 20, (15 + 7 * 5**.5) / 4), P.Icosahedron: (20, 30, 12, 5 * (3 + 5**.5) / 12),
}


@pytest.mark.parametrize("kind", PLATONIC)
def test_a_platonic_solid_is_regular_and_closed(kind):
    faces, edges, corners, full = PLATONIC[kind]
    body = kind(edge_length=2)
    assert (len(body.faces), len(body.edges), len(body.graph.vertices)) == (faces, edges, corners)
    for a, b in body.edges:
        assert np.linalg.norm(body.vertex_coords[a] - body.vertex_coords[b]) == pytest.approx(2)
    assert volume(body) == pytest.approx(8 * full)
    for face in body.faces:
        n = face.node.mesh[2].reshape(-1, 3)
        assert np.abs(n - n[0]).max() == 0 and np.abs((drawn(face) - drawn(face)[0]) @ n[0]).max() < 1e-12


def test_its_parts_have_names_and_colours_of_their_own():
    body = P.Octahedron(edge_length=3, graph_config={"edge_config": {"stroke_width": 4, "stroke_color": P.RED, (0, 2): {"stroke_width": 8}}})
    body.graph[0].set_color(P.RED)
    body.faces[2].set_color(P.YELLOW)
    assert body.graph[0] is body.graph.vertices[0]
    assert body.graph[0].node.base_color != body.graph[1].node.base_color
    assert body.faces[2].node.base_color != body.faces[1].node.base_color
    assert body.graph.edges[0, 2] is body.graph.edges[2, 0]
    assert body.graph.edges[0, 2].node.scale[0] == pytest.approx(0.04)
    assert body.graph.edges[0, 3].node.scale[0] == pytest.approx(0.02)
    assert np.allclose(body.graph[4].get_center(), (0, 0, 1.5 * 2**.5))


def test_without_a_word_its_edges_are_not_seen():
    assert all(e.node.opacity == 0 for e in P.Tetrahedron().graph.edges.values())
    assert all(e.node.opacity == 1 for e in P.Tetrahedron(graph_config={"edge_config": {}}).graph.edges.values())


def test_a_body_moves_as_one_and_a_corner_stays_at_its_faces():
    body = P.Polyhedron([[1, 1, 0], [1, -1, 0], [-1, -1, 0], [-1, 1, 0], [0, 0, 2]],
                        [[0, 1, 4], [1, 2, 4], [2, 3, 4], [3, 0, 4], [0, 1, 2, 3]], color=P.GREEN, opacity=.5)
    body.shift(P.RIGHT)
    assert np.allclose(body.graph[4].get_center(), (1, 0, 2))
    body.graph[4].scale(2)
    assert body.graph[4].node.scale[0] == pytest.approx(0.16)
    for move in (lambda m: m.shift(P.UP), lambda m: m.move_to(P.UP), lambda m: m.animate.shift(P.UP)):
        with pytest.raises(NotImplementedError, match="corner"):
            move(body.graph[4])
    assert np.allclose(body.graph[4].get_center(), (1, 0, 2))


def test_a_face_with_a_corner_inwards_is_filled_and_no_more():
    dart = P.Polyhedron([(0, 0, 0), (2, 0, 0), (0.5, 0.5, 0), (0, 2, 0)], [[0, 1, 2, 3]])
    p, t = drawn(dart.faces[0]), dart.faces[0].node.mesh[1].reshape(-1, 3)
    assert np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])[:, 2].sum() / 2 == pytest.approx(1)


def test_a_hull_holds_every_point_and_its_flat_sides_are_one_face_each():
    cube = P.ConvexHull3D(*itertools.product((-1, 1), repeat=3), (0, 0, 0), (0.5, 0, 1))
    assert (len(cube.faces), len(cube.edges), len(cube.graph.vertices)) == (6, 12, 8)
    assert volume(cube) == pytest.approx(8)
    points = np.random.default_rng(1).normal(size=(60, 3))
    hull = P.ConvexHull3D(*points, faces_config={"stroke_opacity": 0})
    for face in hull.faces:
        n, at = face.node.mesh[2].reshape(-1, 3)[0], drawn(face)[0]
        out = (points - at) @ (n if (hull.vertex_coords.mean(0) - at) @ n < 0 else -n)
        assert out.max() < 1e-9
    assert len(hull.vertex_coords) - len(hull.edges) + len(hull.faces) == 2


@pytest.mark.parametrize("make, says", [
    (lambda: P.Polyhedron([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [[0, 1, 3]]), "face 0"),
    (lambda: P.Polyhedron([(0, 0, 0), (1, 0, 0), (2, 0, 0)], [[0, 1, 2]]), "no area"),
    (lambda: P.Polyhedron([(0, 0, 0), (1, 0, 0), (1, 1, 1), (0, 1, 0)], [[0, 1, 2, 3]]), "one plane"),
    (lambda: P.Polyhedron([(0, 0, 0), (P.ValueTracker(1).value, 0, 0), (0, 1, 0)], [[0, 1, 2]]), "follows a value"),
    (lambda: P.Tetrahedron(P.ValueTracker(1).value), "animate its scale"),
    (lambda: P.Tetrahedron(faces_config={"stroke_width": 2}), "edge_config"),
    (lambda: P.Tetrahedron(colour=P.RED), "colour"),
    (lambda: P.Tetrahedron(graph_config={"labels": True}), "labels"),
    (lambda: P.ConvexHull3D((0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0)), "one plane"),
])
def test_what_it_cannot_make_is_refused_by_name(make, says):
    with pytest.raises(DiagnosticError, match=says):
        make()
