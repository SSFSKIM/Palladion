"""Manim's graph layouts by name equal Manim CE 0.20.1's positions within 1e-9 on the
registered graphs (C3 V8; golden `tests/parity/goldens/graph_layouts.json`, made by
`tests/parity/generators/graph_layouts.py`, whose docstring says what is registered)."""

from __future__ import annotations

import base64
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from palladion.graph import LAYOUTS, graph_layout

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "graph_layouts.json").read_text())
CASES = GOLDEN["cases"]
TOL = 1e-9
# networkx computes `shell` in single precision, and numpy's float32 cosine and sine differ by
# one unit in the last place between hosts (measured: 1.19e-7 on one coordinate of a wheel, the
# Mac that made the golden against the Linux reference machine). Two such units at a radius of 3.
TOL_SINGLE = 1e-6


def _arg(v):
    if isinstance(v, dict) and set(v) == {"tuple"}:
        return tuple(v["tuple"])
    if isinstance(v, dict):
        return {k: _arg(x) for k, x in v.items()}
    return v


def _kwargs(case) -> dict:
    return {k: _arg(case[k]) for k in ("layout_scale", "layout_config", "root_vertex", "partitions") if k in case}


def _id(case) -> str:
    extra = {k: case[k] for k in ("layout_scale", "layout_config", "root_vertex", "partitions") if k in case}
    return f"{case['name']}-{case['layout']}-{'d' if case['directed'] else 'u'}-{json.dumps(extra, sort_keys=True)}"


def _expected(case) -> np.ndarray:
    v = case["positions"]
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def test_the_golden_registers_every_layout_of_manim():
    assert GOLDEN["manim"] == "0.20.1"
    assert {c["layout"] for c in CASES} == set(LAYOUTS) - {"layered"}
    assert len(LAYOUTS) == 11


@pytest.mark.parametrize("case", CASES, ids=_id)
def test_positions_equal_manims(case):
    vertices = case["vertices"]
    edges = [tuple(e) for e in case["edges"]]
    got = graph_layout(vertices, edges, case["layout"], directed=case["directed"], **_kwargs(case))
    assert list(got) == vertices
    positions = np.array([got[v] for v in vertices])
    expected = _expected(case)
    if case["layout"] == "spectral":  # Manim's sign is its host's eigensolver's; ours is the convention's
        assert "center" not in case.get("layout_config", {})
        expected = _first_clear_coordinate_positive(expected)
    np.testing.assert_allclose(positions, expected, rtol=0, atol=TOL_SINGLE if case["layout"] == "shell" else TOL)


def _first_clear_coordinate_positive(points: np.ndarray, centre=0.0) -> np.ndarray:
    """`points` with each axis negated about `centre` where its first coordinate that is not
    negligible (1e-6 of the axis's largest) is negative: the sign convention of `spectral`."""
    out = np.array(points, dtype=float)
    for a in range(out.shape[1]):
        d = out[:, a] - centre
        clear = np.flatnonzero(np.abs(d) > 1e-6 * np.abs(d).max()) if np.abs(d).max() > 0 else []
        if len(clear) and d[clear[0]] < 0:
            out[:, a] = centre - d
    return out


def _negating(fn, columns):
    """`fn`, an eigensolver returning `(values, vectors)`, with the given columns of the
    vectors negated: another host's equally valid answer."""
    def solve(*args, **kwargs):
        values, vectors = fn(*args, **kwargs)
        vectors = np.array(vectors)
        vectors[:, columns] *= -1
        return values, vectors
    return solve


# A tree with simple Laplacian eigenvalues, and one of 500 vertices: the dense and the iterative solve.
SMALL = (list(range(10)), [(0, 1), (1, 2), (2, 3), (3, 4), (1, 5), (5, 6), (2, 7), (7, 8), (8, 9)])
LARGE = (list(range(520)), [(i, i + 1) for i in range(499)] + [(400, 500 + j) for j in range(20)])


@pytest.mark.parametrize("dim", [2, 3])
@pytest.mark.parametrize("graph", [SMALL, LARGE], ids=["dense", "iterative"])
def test_spectral_does_not_mirror_with_the_sign_of_an_eigenvector(monkeypatch, graph, dim):
    """An eigenvector's sign is whatever the host's linear algebra returns; a layout is not
    mirrored by it."""
    import scipy.sparse.linalg

    vertices, edges = graph
    want = graph_layout(vertices, edges, "spectral", layout_config={"dim": dim})
    for columns in (slice(None), slice(0, None, 2), slice(1, None, 2)):  # all, even, odd: each axis and both
        with monkeypatch.context() as m:
            m.setattr(np.linalg, "eig", _negating(np.linalg.eig, columns))
            m.setattr(scipy.sparse.linalg, "eigsh", _negating(scipy.sparse.linalg.eigsh, columns))
            got = graph_layout(vertices, edges, "spectral", layout_config={"dim": dim})
        for v in vertices:
            np.testing.assert_array_equal(got[v], want[v])


@pytest.mark.parametrize("vertices,edges,config", [
    (list("cabde"), [("a", "b"), ("b", "c"), ("c", "d"), ("d", "e")], {}),  # c, the middle, has x = 0
    ([1, 0, 2, 3, 4, 5], [(i, i + 1) for i in range(5)], {}),  # 1 has y = 0
    ([1, 0, 2, 3, 4, 5], [(i, i + 1) for i in range(5)], {"center": [1.0, -2.0], "dim": 2}),
    ([2, 0, 1, 3, 4], [(i, i + 1) for i in range(4)], {"dim": 3}),
    ([250, *range(250), *range(251, 501)], [(i, i + 1) for i in range(500)], {}),  # 250, the middle, has x = 0
])
def test_spectral_puts_each_axiss_first_clear_coordinate_on_the_positive_side(vertices, edges, config):
    got = graph_layout(vertices, edges, "spectral", layout_config=config)
    dim = config.get("dim", 2)
    points = np.array([got[v][:dim] for v in vertices])
    centre = np.array(config.get("center", np.zeros(dim)))
    assert np.abs(points[0] - centre).min() < 1e-9 * np.abs(points - centre).max()  # the case this test is for
    np.testing.assert_array_equal(_first_clear_coordinate_positive(points - centre) + centre, points)


@pytest.mark.parametrize("scale", [-2, (2.0, -1.0), np.array([-2.0, 1.0])], ids=["all", "y", "x-array"])
@pytest.mark.parametrize("vertices", [list(range(4)), list(range(501))], ids=["dense", "iterative"])
def test_spectrals_rule_is_on_the_positions_under_a_negative_scale_too(vertices, scale):
    """A negative `layout_scale`, which networkx also takes per axis, turns an axis over after the
    solve; the rule is stated on the positions, so the first clear coordinate is on the positive
    side there as well."""
    edges = [(i, i + 1) for i in range(len(vertices) - 1)]
    centre = np.array([1.0, -2.0])
    got = graph_layout(vertices, edges, "spectral", layout_scale=scale, layout_config={"center": list(centre)})
    points = np.array([got[v][:2] for v in vertices])
    assert np.abs(points - centre).max() > 0.5  # laid out, about the centre asked for
    np.testing.assert_array_equal(_first_clear_coordinate_positive(points - centre) + centre, points)


def test_spectral_mirrors_whole_axes_only_whatever_the_scale():
    """networkx's rescaling broadcasts its scale, one factor per vertex included. The convention
    turns an axis over whole: every vertex is as far from the centre on each axis as networkx puts it."""
    import networkx as nx

    vertices, edges = list(range(4)), [(0, 1), (1, 2), (2, 3)]
    scale, centre = [[2.0], [-2.0], [2.0], [2.0]], np.array([1.0, -2.0])
    g = nx.Graph()
    g.add_nodes_from(vertices)
    g.add_edges_from(edges)
    theirs = nx.spectral_layout(g, scale=scale, center=centre)
    got = graph_layout(vertices, edges, "spectral", layout_scale=scale, layout_config={"center": list(centre)})
    ours, theirs = (np.array([m[v][:2] for v in vertices]) - centre for m in (got, theirs))
    np.testing.assert_allclose(np.abs(ours), np.abs(theirs), rtol=0, atol=TOL)
    for axis in range(2):
        assert np.allclose(ours[:, axis], theirs[:, axis], atol=TOL) or np.allclose(ours[:, axis], -theirs[:, axis], atol=TOL)
    np.testing.assert_array_equal(_first_clear_coordinate_positive(ours), ours)


def test_a_layout_with_no_seed_is_the_layout_of_seed_0():
    """Manim draws a new `spring` or `random` layout each run; a build here is reproducible."""
    vertices, edges = list(range(6)), [(i, i + 1) for i in range(5)]
    for name in ("spring", "random"):
        a = graph_layout(vertices, edges, name)
        b = graph_layout(vertices, edges, name, layout_config={"seed": 0})
        assert all(np.array_equal(a[v], b[v]) for v in vertices)


def test_a_seed_of_none_is_no_seed():
    vertices, edges = list(range(6)), [(i, i + 1) for i in range(5)]
    for name in ("spring", "random"):
        a = graph_layout(vertices, edges, name, layout_config={"seed": None})
        b = graph_layout(vertices, edges, name)
        assert all(np.array_equal(a[v], b[v]) for v in vertices)


def test_nothing_is_drawn_from_the_processs_random_generator():
    """networkx starts `kamada_kawai` in three dimensions from unseeded random positions,
    and from 500 vertices solves `spectral` from a random vector: the same call twice
    gave two layouts. A layout here is the same on every call."""
    path = (list(range(5)), [(i, i + 1) for i in range(4)])
    long_path = (list(range(500)), [(i, i + 1) for i in range(499)])
    for vertices, edges, name, config in ((*path, "kamada_kawai", {"dim": 3}), (*long_path, "spectral", {})):
        a = graph_layout(vertices, edges, name, layout_config=config)
        b = graph_layout(vertices, edges, name, layout_config=config)
        assert all(np.array_equal(a[v], b[v]) for v in vertices), name
    assert a[0][0] != a[499][0] and abs(a[0][0]) == pytest.approx(2.0)  # the path laid along its Fiedler vector


def test_a_map_may_name_vertices_the_graph_lacks_as_in_networkx():
    dist = {u: {v: abs(ord(u) - ord(v)) for v in "abcd"} for u in "abcd"}
    named = graph_layout(list("abc"), [("a", "b"), ("b", "c")], "kamada_kawai", layout_config={"dist": dist})
    number = {"a": 0, "b": 1, "c": 2, "d": 3}
    numbered = graph_layout([0, 1, 2], [(0, 1), (1, 2)], "kamada_kawai",
                            layout_config={"dist": {number[u]: {number[v]: d for v, d in row.items()}
                                                    for u, row in dist.items()}})
    assert all(np.array_equal(named[v], numbered[number[v]]) for v in "abc")
    graph_layout(list("abc"), [("a", "b")], "spring", layout_config={"pos": {"a": [0, 0], "zz": [1, 1]}})


def test_a_seed_is_a_whole_number():
    for seed in (np.random, np.random.RandomState(3), 1.5, True):
        with pytest.raises(TypeError, match="seed is a whole number"):
            graph_layout([0, 1], [(0, 1)], "spring", layout_config={"seed": seed})
    a = graph_layout([0, 1, 2], [(0, 1)], "random", layout_config={"seed": np.int64(4)})
    b = graph_layout([0, 1, 2], [(0, 1)], "random", layout_config={"seed": 4})
    assert all(np.array_equal(a[v], b[v]) for v in a)


def test_a_position_given_for_what_the_graph_lacks_counts_as_in_networkx():
    # spring draws the free vertices from the range of every position it is given.
    config = {"fixed": ["a"], "iterations": 0}
    named = graph_layout(["a", "b"], [("a", "b")], "spring",
                         layout_config={**config, "pos": {"a": [0.0, 0.0], "other": [5.0, 5.0]}})
    numbered = graph_layout([0, 1], [(0, 1)], "spring",
                            layout_config={"fixed": [0], "iterations": 0, "pos": {0: [0.0, 0.0], 2: [5.0, 5.0]}})
    assert np.array_equal(named["b"], numbered[1])


def test_a_set_of_vertices_is_taken_in_the_order_of_the_vertices():
    names = list("abcdefghij")
    inner = ["b", "i", "j"]
    outer = [v for v in names if v not in inner]
    want = graph_layout(names, [], "shell", layout_config={"nlist": [inner, outer]})
    named = graph_layout(names, [], "shell", layout_config={"nlist": [set(inner), set(outer)]})
    numbered = graph_layout(list(range(10)), [], "shell",
                            layout_config={"nlist": [{9, 8, 1}, set(range(10)) - {1, 8, 9}]})
    for i, v in enumerate(names):
        assert np.array_equal(named[v], want[v]) and np.array_equal(numbered[i], want[v])


def test_a_fixed_vertex_the_graph_lacks_is_passed_on_as_in_networkx():
    graph_layout(["a", "b"], [("a", "b")], "spring",
                 layout_config={"pos": {"a": [0.0, 0.0], "other": [5.0, 5.0]}, "fixed": ["a", "other"]})


def test_a_vertex_that_is_nan_is_numbered_like_a_name():
    nan = float("nan")
    got = graph_layout([nan, 1, 2], [(nan, 1)], "partite", partitions=[[nan], [1, 2]])
    want = graph_layout([0, 1, 2], [(0, 1)], "partite", partitions=[[0], [1, 2]])
    assert all(np.array_equal(got[v], want[i]) for i, v in enumerate([nan, 1, 2]))


def test_arguments_are_not_changed():
    config = {"orientation": "up"}
    graph_layout([0, 1], [(0, 1)], "tree", layout_config=config, root_vertex=0)
    assert config == {"orientation": "up"}


def test_positions_given_are_returned_as_points():
    got = graph_layout(["a", "b"], [("a", "b")], {"a": [1, 2, 0], "b": (0.5, -1, 0)})
    assert got["a"].tolist() == [1.0, 2.0, 0.0] and got["b"].tolist() == [0.5, -1.0, 0.0]


def test_a_layout_function_gets_a_networkx_graph_as_in_manim():
    import networkx as nx

    seen = {}

    def columns(graph, scale=2, step=1.0):
        seen["graph"], seen["scale"] = graph, scale
        return {v: np.array([i * step, 0.0, 0.0]) for i, v in enumerate(graph.nodes)}

    got = graph_layout(["a", "b", "c"], [("a", "b")], columns, layout_scale=3, layout_config={"step": 0.5}, directed=True)
    assert isinstance(seen["graph"], nx.DiGraph) and seen["scale"] == 3
    assert list(seen["graph"].edges) == [("a", "b")] and got["c"].tolist() == [1.0, 0.0, 0.0]


def test_what_manim_refuses_is_refused():
    with pytest.raises(ValueError, match="root_vertex"):
        graph_layout([0, 1], [(0, 1)], "tree")
    with pytest.raises(ValueError, match="trees"):
        graph_layout([0, 1, 2], [(0, 1), (1, 2), (2, 0)], "tree", root_vertex=0)
    with pytest.raises(ValueError, match="partitions"):
        graph_layout([0, 1], [(0, 1)], "partite")
    with pytest.raises(ValueError, match="neither"):
        graph_layout([0, 1], [(0, 1)], "no_such_layout")


def test_a_tree_whose_edges_lead_toward_the_root_names_the_vertex_not_reached():
    with pytest.raises(ValueError, match="not reached from root_vertex 1"):
        graph_layout([0, 1], [(0, 1)], "tree", root_vertex=1, directed=True)


def test_no_vertices_is_no_positions():
    assert graph_layout([], [], "circular") == {}


def test_the_sdk_imports_neither_networkx_nor_scipy():
    """The builder's start-up is on the speed path (C1's condition on the dependency):
    the libraries load at the first layout that calls them."""
    code = ("import sys\nfrom palladion import *\nimport palladion.graph\n"
            "print(sorted(m for m in ('networkx', 'scipy') if m in sys.modules))")
    out = subprocess.run([sys.executable, "-c", code], check=True, capture_output=True, text=True).stdout
    assert out.strip() == "[]"


NAMED = (["root", "b", "a", "leaf", "c", "alone"], [("root", "b"), ("root", "a"), ("a", "leaf"), ("b", "c")])
NUMBER = {v: i for i, v in enumerate(NAMED[0])}
NUMBERED = (list(range(6)), [(NUMBER[u], NUMBER[v]) for u, v in NAMED[1]])
# (layout, the call's keywords on the named graph, the same on the numbered one)
NAMED_CALLS = [
    ("planar", {}, {}),
    ("partite", {"partitions": [["root"], ["a", "b"]], "layout_config": {"align": "horizontal"}},
     {"partitions": [[0], [2, 1]], "layout_config": {"align": "horizontal"}}),
    ("shell", {"layout_config": {"nlist": [["root"], ["a", "b", "c"], ["leaf", "alone"]]}},
     {"layout_config": {"nlist": [[0], [2, 1, 4], [3, 5]]}}),
    ("spring", {"layout_config": {"pos": {"root": [0.0, 0.0], "a": [1.0, 0.5]}, "fixed": ["root"]}},
     {"layout_config": {"pos": {0: [0.0, 0.0], 2: [1.0, 0.5]}, "fixed": [0]}}),
    ("tree", {"root_vertex": "a", "extra_edge": ("c", "alone")}, {"root_vertex": 2, "extra_edge": (4, 5)}),
]


@pytest.mark.parametrize("layout,named,numbered", NAMED_CALLS, ids=[c[0] for c in NAMED_CALLS])
def test_named_vertices_are_laid_out_as_the_same_graph_numbered_in_order(layout, named, numbered):
    """networkx iterates sets of vertices in `planar` and `partite`, so in Manim a graph
    of strings is laid out differently from run to run. Here it gets the layout of the
    same graph with its vertices numbered in the order given."""
    named, numbered = dict(named), dict(numbered)
    got = graph_layout(NAMED[0], NAMED[1] + [e for e in [named.pop("extra_edge", None)] if e], layout, **named)
    want = graph_layout(NUMBERED[0], NUMBERED[1] + [e for e in [numbered.pop("extra_edge", None)] if e], layout,
                        **numbered)
    for v in NAMED[0]:
        np.testing.assert_array_equal(got[v], want[NUMBER[v]])


def test_a_layout_is_the_same_in_every_process():
    code = ("import sys\nfrom palladion.graph import graph_layout\n"
            f"vs, es = {NAMED!r}\n"
            "out = []\n"
            "for name, kw in (('planar', {}), ('partite', {'partitions': [['root'], ['a', 'b']]}), ('spring', {}),\n"
            "                 ('kamada_kawai', {}), ('circular', {}), ('layered', {}),\n"
            "                 ('partite', {'partitions': [{'root', 'leaf'}, {'a', 'b', 'c'}]}),\n"
            "                 ('shell', {'layout_config': {'nlist': [{'b', 'c', 'alone'}, {'root', 'a', 'leaf'}]}}),\n"
            "                 ('partite', {'partitions': [['root']],\n"
            "                              'layout_config': {'subset_key': {0: {'root', 'c'}, 1: {'a', 'b', 'leaf', 'alone'}}}})):\n"
            "    p = graph_layout(vs, es, name, **kw)\n"
            "    out.append(b''.join(p[v].tobytes() for v in vs).hex())\n"
            "print('\\n'.join(out))")
    runs = []
    for seed in ("1", "2", "3"):
        env = {**__import__("os").environ, "PYTHONHASHSEED": seed}
        runs.append(subprocess.run([sys.executable, "-c", code], check=True, capture_output=True, text=True, env=env).stdout)
    assert runs[0] == runs[1] == runs[2] and len(runs[0].split()) == 9
