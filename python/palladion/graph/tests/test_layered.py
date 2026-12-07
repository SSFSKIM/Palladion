"""The layered layout (C3 V8): layers by longest path, crossings reduced, boxes kept apart,
and every edge routed past every node's box and ending on its two nodes' outlines."""

from __future__ import annotations

import itertools
import subprocess
import sys

import numpy as np
import pytest

from palladion.graph import graph_layout, layered_layout

FLOW = (["start", "read", "valid", "fix", "store", "report", "done"],
        [("start", "read"), ("read", "valid"), ("valid", "fix"), ("fix", "read"), ("valid", "store"),
         ("store", "report"), ("start", "report"), ("report", "done"), ("valid", "done")])
SIZES = {"start": (1.2, 0.6), "read": (1.6, 0.6), "valid": (1.0, 1.0), "fix": (0.8, 0.5), "store": (1.4, 0.7),
         "report": (2.0, 0.6), "done": (1.0, 0.6)}


def composed_graphs():
    """Graphs made for this test: a flowchart with a cycle and long edges, a dense
    layered graph, a graph of two parts, and seeded random graphs."""
    yield "flow", FLOW[0], FLOW[1], SIZES
    vs = list(range(12))
    yield "dense", vs, [(a, b) for a in vs for b in vs if a < b and (a * 7 + b * 3) % 5 == 0], (0.9, 0.5)
    yield "parts", list("abcdefg"), [("a", "b"), ("b", "c"), ("a", "c"), ("d", "e"), ("f", "f")], (0.7, 0.4)
    state = 12345
    for trial in range(8):
        n = 6 + trial
        es = []
        for a, b in itertools.permutations(range(n), 2):
            state = (state * 1103515245 + 12345) % 2 ** 31
            if state % 100 < 22:
                es.append((a, b))
        yield f"random{trial}", list(range(n)), es, {v: (0.4 + (v % 3) * 0.3, 0.3 + (v % 2) * 0.4) for v in range(n)}


GRAPHS = list(composed_graphs())
IDS = [g[0] for g in GRAPHS]


def box_of(layout, sizes, v):
    w, h = sizes[v] if isinstance(sizes, dict) else sizes
    x, y, _ = layout.positions[v]
    return x - w / 2, y - h / 2, x + w / 2, y + h / 2


def curve_points(route, samples=64):
    t = np.linspace(0, 1, samples)[:, None]
    for p0, p1, p2, p3 in route.reshape(-1, 4, 3):
        yield from (1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t ** 2 * p2 + t ** 3 * p3


def test_a_vertex_is_one_layer_past_the_longest_path_to_it():
    got = layered_layout("abcd", [("a", "b"), ("b", "c"), ("a", "c"), ("c", "d"), ("a", "d")])
    assert got.layers == (("a",), ("b",), ("c",), ("d",))
    ys = [got.positions[v][1] for v in "abcd"]
    assert ys == sorted(ys, reverse=True) and np.allclose(np.diff(ys), -1.0)  # down, a layer_gap apart


def test_an_edge_that_closes_a_cycle_is_drawn_against_the_layers():
    got = layered_layout("abc", [("a", "b"), ("b", "c"), ("c", "a")], sizes=(1.0, 0.5))
    assert got.layers == (("a",), ("b",), ("c",))
    back = got.routes[2]
    c, a = got.positions["c"], got.positions["a"]
    assert back[0].tolist() == [c[0], c[1] + 0.25, 0.0] and back[-1].tolist() == [a[0], a[1] - 0.25, 0.0]


def test_two_edges_that_cross_as_given_are_uncrossed():
    got = layered_layout("abcd", [("a", "d"), ("b", "c")])
    x = {v: got.positions[v][0] for v in "abcd"}
    assert (x["a"] < x["b"]) == (x["d"] < x["c"])


@pytest.mark.parametrize("name,vertices,edges,sizes", GRAPHS, ids=IDS)
def test_boxes_keep_their_gaps(name, vertices, edges, sizes):
    got = layered_layout(vertices, edges, sizes=sizes, layer_gap=0.8, node_gap=0.3)
    assert sorted((v for layer in got.layers for v in layer), key=str) == sorted(vertices, key=str)
    for layer in got.layers:
        for u, v in zip(layer, layer[1:]):
            assert box_of(got, sizes, v)[0] - box_of(got, sizes, u)[2] >= 0.3 - 1e-12
    for upper, lower in zip(got.layers, got.layers[1:]):
        assert min(box_of(got, sizes, v)[1] for v in upper) - max(box_of(got, sizes, v)[3] for v in lower) >= 0.8 - 1e-12
    boxes = np.array([box_of(got, sizes, v) for v in vertices])
    assert np.allclose(boxes[:, :2].min(axis=0) + boxes[:, 2:].max(axis=0), 0.0, atol=1e-12)  # centred


@pytest.mark.parametrize("route", ["smooth", "polyline"])
@pytest.mark.parametrize("name,vertices,edges,sizes", GRAPHS, ids=IDS)
def test_a_route_enters_no_box_and_ends_on_its_nodes_outlines(name, vertices, edges, sizes, route):
    got = layered_layout(vertices, edges, sizes=sizes, route=route)
    assert len(got.routes) == len(edges)
    boxes = {v: box_of(got, sizes, v) for v in vertices}
    eps = 1e-9
    for (u, v), r in zip(edges, got.routes):
        assert r.shape[1] == 3 and len(r) % 4 == 0 and len(r) >= 4
        curves = r.reshape(-1, 4, 3)
        assert np.array_equal(curves[1:, 0], curves[:-1, 3])  # each curve starts where the last ended
        pts = np.array(list(curve_points(r)))
        for w, (x0, y0, x1, y1) in boxes.items():
            inside = (pts[:, 0] > x0 + eps) & (pts[:, 0] < x1 - eps) & (pts[:, 1] > y0 + eps) & (pts[:, 1] < y1 - eps)
            assert not inside.any(), f"the route of {u}->{v} enters the box of {w}"
        for end, node in ((r[0], u), (r[-1], v)):
            x0, y0, x1, y1 = boxes[node]
            on_edge = (min(abs(end[0] - x0), abs(end[0] - x1)) < eps and y0 - eps <= end[1] <= y1 + eps) or \
                      (min(abs(end[1] - y0), abs(end[1] - y1)) < eps and x0 - eps <= end[0] <= x1 + eps)
            assert on_edge, f"the route of {u}->{v} does not end on the outline of {node}"
            if u != v:  # at the middle of the side, where an ellipse in the box meets it too
                assert abs(end[0] - got.positions[node][0]) < eps


def test_a_long_edge_runs_straight_beside_the_chain_it_skips():
    got = layered_layout("abcd", [("a", "b"), ("b", "c"), ("c", "d"), ("a", "d")], sizes=(1.0, 0.5))
    long = got.routes[3].reshape(-1, 4, 3)
    through = [c for c in long if c[0][0] == c[3][0]]  # the straight runs through the two layers between
    assert len(through) >= 2 and len({c[0][0] for c in through[-2:]}) == 1


def test_the_direction_turns_the_same_layout():
    down = layered_layout(*FLOW, sizes=SIZES)
    for direction, turn in (("up", lambda p: [p[0], -p[1], 0.0]),):
        other = layered_layout(*FLOW, sizes=SIZES, direction=direction)
        for v in FLOW[0]:
            assert other.positions[v].tolist() == turn(down.positions[v])
    turned = {v: (h, w) for v, (w, h) in SIZES.items()}
    right = layered_layout(*FLOW, sizes=turned, direction="right")
    left = layered_layout(*FLOW, sizes=turned, direction="left")
    for v in FLOW[0]:
        x, y, _ = down.positions[v]
        assert right.positions[v].tolist() == [-y, -x, 0.0] and left.positions[v].tolist() == [y, -x, 0.0]
    for a, b in zip(down.routes, right.routes):
        assert np.array_equal(b, np.stack([-a[:, 1], -a[:, 0], a[:, 2]], axis=1))


def test_vertices_without_sizes_are_points_and_a_lone_vertex_is_in_the_first_layer():
    got = layered_layout(["a", "b", "lone"], [("a", "b")])
    assert got.layers[0] == ("a", "lone") and got.routes[0][0].tolist() == got.positions["a"].tolist()


def test_what_is_not_a_graph_is_refused():
    with pytest.raises(ValueError, match="'z', which is not a vertex"):
        layered_layout(["a"], [("a", "z")])
    with pytest.raises(ValueError, match="listed twice"):
        layered_layout(["a", "a"], [])
    with pytest.raises(ValueError, match="direction"):
        layered_layout(["a"], [], direction="diagonal")
    assert layered_layout([], []).positions == {}


def test_by_name_it_gives_the_same_positions():
    by_name = graph_layout(*FLOW, "layered", layout_config={"sizes": SIZES, "node_gap": 0.4}, directed=True)
    direct = layered_layout(*FLOW, sizes=SIZES, node_gap=0.4)
    assert all(np.array_equal(by_name[v], direct.positions[v]) for v in FLOW[0])


def test_the_same_graph_gives_the_same_bytes_in_any_process():
    code = ("from palladion.graph import layered_layout\n"
            f"vs, es, sizes = {FLOW[0]!r}, {FLOW[1]!r}, {SIZES!r}\n"
            "L = layered_layout(vs, es, sizes=sizes)\n"
            "print(b''.join(L.positions[v].tobytes() for v in vs).hex(), b''.join(r.tobytes() for r in L.routes).hex(),\n"
            "      L.layers)")
    runs = set()
    for seed in ("1", "2", "3"):
        env = {**__import__("os").environ, "PYTHONHASHSEED": seed}
        runs.add(subprocess.run([sys.executable, "-c", code], check=True, capture_output=True, text=True, env=env).stdout)
    assert len(runs) == 1
