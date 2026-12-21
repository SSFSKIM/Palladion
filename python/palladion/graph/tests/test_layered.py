"""The layered layout (C3 V8): layers by longest path, crossings reduced, boxes kept apart,
and every edge routed past every node's box and ending on its two nodes' outlines."""

from __future__ import annotations

import itertools
import subprocess
import sys

import numpy as np
import pytest

from palladion.graph import graph_layout, layered_layout
from palladion.graph.layered import _Layers, _longest_path_ranks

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


def test_a_crossing_the_first_order_leaves_is_removed():
    # Walked depth-first, 0 reaches 1, then 2 and 3 through it: layers (0), (1), (2, 3) with a
    # waypoint for 0->2 left of... the first order has one crossing, and sweeping removes it.
    edges = [(0, 1), (0, 2), (1, 2), (1, 3)]
    rank = _longest_path_ranks(4, edges)
    g = _Layers(4, rank, dict(enumerate(edges)))
    assert g.crossings(g.order) == 1
    g.reduce_crossings()
    assert g.crossings(g.order) == 0
    got = layered_layout(range(4), edges)

    def crosses(e, f):  # two edges between the same pair of layers, by their ends' order
        (a, b), (c, d) = e, f
        x = {v: got.positions[v][0] for v in (a, b, c, d)}
        return (x[a] - x[c]) * (x[b] - x[d]) < 0

    assert not crosses((1, 2), (1, 3)) and got.layers[2] in ((2, 3), (3, 2))


def test_an_edge_passing_a_box_keeps_edge_gap_from_it():
    got = layered_layout("abc", [("a", "b"), ("b", "c"), ("a", "c")], sizes=(1.0, 1.0), node_gap=0.2, edge_gap=2.0)
    passing = [c[0][0] for c in got.routes[2].reshape(-1, 4, 3) if c[0][0] == c[3][0] and c[0][1] != c[3][1]]
    b = got.positions["b"]
    assert passing and all(abs(x - b[0]) - 0.5 >= 2.0 - 1e-12 for x in passing)


def test_boxes_keep_node_gap_with_an_edge_passing_between_them():
    edges = [(0, 1), (0, 2), (0, 3), (1, 2)]
    got = layered_layout(range(4), edges, sizes=(1.0, 1.0), node_gap=1.0, edge_gap=0.1)
    for layer in got.layers:
        for u, v in zip(layer, layer[1:]):
            assert got.positions[v][0] - got.positions[u][0] >= 1.0 + 1.0 - 1e-12, (u, v)


def test_loops_at_one_vertex_nest_and_a_loop_takes_the_side_with_room():
    two = layered_layout(["a"], [("a", "a"), ("a", "a")], sizes=(1.0, 0.6))
    reach = [np.array(list(curve_points(r)))[:, 0].max() for r in two.routes]
    assert reach[0] > reach[1] + 0.1 > 0.5 + 0.2
    touching = layered_layout(["a", "b"], [("a", "a")], sizes=(1.0, 1.0), node_gap=0.0)
    loop = np.array(list(curve_points(touching.routes[0])))
    left_edge = touching.positions["a"][0] - 0.5
    assert loop[:, 0].min() < left_edge - 0.1 and loop[0].tolist() == [left_edge, 0.0, 0.0]


def test_edges_that_share_both_ends_do_not_lie_on_one_curve():
    for route in ("smooth", "polyline"):
        there_and_back = layered_layout("ab", [("a", "b"), ("b", "a")], sizes=(1.0, 0.5), route=route)
        twice = layered_layout("ab", [("a", "b"), ("a", "b"), ("a", "b")], sizes=(1.0, 0.5), route=route)
        for got in (there_and_back, twice):
            middles = [np.array(list(curve_points(r, samples=65)))[len(r) // 4 * 65 // 2] for r in got.routes]
            xs = sorted(m[0] for m in middles)
            assert all(b - a > 0.2 for a, b in zip(xs, xs[1:])), (route, xs)  # edge_gap = 0.25 apart
        assert there_and_back.routes[0][0].tolist() == there_and_back.routes[1][-1].tolist()  # the same ports


def test_a_loop_has_room_wherever_a_box_leaves_it():
    alone = layered_layout(["a"], [("a", "a")], sizes=(1.0, 0.6), layer_gap=0.0)
    loop = np.array(list(curve_points(alone.routes[0])))
    assert loop[:, 0].max() > 0.5 + 0.1 and np.allclose(loop[0], [0.5, 0.0, 0.0]) and np.allclose(loop[-1], loop[0])
    crowded = layered_layout("bac", [("a", "a")], sizes=(1.0, 0.6), node_gap=0.3)  # a box on either side
    assert crowded.layers == (("b", "a", "c"),)
    reach = np.array(list(curve_points(crowded.routes[0])))[:, 0].max()
    assert crowded.positions["a"][0] + 0.5 < reach < crowded.positions["c"][0] - 0.5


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
    with pytest.raises(ValueError, match="layer_gap is a finite length"):
        layered_layout(["a", "b"], [("a", "b")], layer_gap=float("inf"))
    with pytest.raises(ValueError, match="node_gap"):
        layered_layout(["a"], [], node_gap=-1)
    with pytest.raises(ValueError, match="the size of 'a'"):
        layered_layout(["a"], [], sizes={"a": (1, -2)})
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


@pytest.mark.parametrize("style", ["smooth", "polyline"])
def test_ports_follow_neighbour_order_even_with_a_return_link(style):
    edges = [("a", "c"), ("b", "c"), ("c", "a")]
    plan = layered_layout("abc", edges, sizes=(1.5, .5), route=style, port_spacing=.32)
    into_c = [plan.routes[0][-1], plan.routes[1][-1], plan.routes[2][0]]
    np.testing.assert_allclose(np.diff(sorted(p[0] for p in into_c)), [.32, .32], atol=1e-9)
    x = plan.positions
    for q in (0, 2):
        assert (into_c[q][0] - into_c[1][0]) * (x["a"][0] - x["b"][0]) > 0.
