"""Incidence and occupancy of the rendered diagram, not just layout coordinates."""

from itertools import combinations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.rate import linear


def sample(curves):
    t = np.linspace(0, 1, 81)
    u = 1 - t
    weights = np.stack([u**3, 3*t*u*u, 3*t*t*u, t**3], axis=1)
    return (weights @ curves.reshape(-1, 4, 3)).reshape(-1, 3)[:, :2]


def diagram(scene, chart, tmp_path, pld_ir):
    scene.add(chart)
    for k, label in chart.labels.items():
        scene.add(P.Dot(label.live.get_corner(P.DL), key=f"lo.{k}"),
                  P.Dot(label.live.get_corner(P.UR), key=f"hi.{k}"))
    scene.timeline = P.Sequential(chart.advance(), chart.phase.animate(rate_func=linear).set_value(0), P.Wait(.2))
    return _run(scene, tmp_path, pld_ir)


@pytest.mark.parametrize("direction", ["down", "right"])
def test_routed_flow_preserves_incidence_and_clearance(direction, release, pld_ir, tmp_path):
    from palladion.chart import Flowchart

    first = {"start": ["check", "done"], "check": ["done", "fix"], "fix": ["check"], "done": []}
    last = {"done": [], "check": ["done", "extra"], "extra": ["done", "extra"], "start": ["check"]}
    chart = Flowchart(first, last, labels={"extra": "Second opinion", "fix": "Retry"},
                      direction=direction, key="flow")
    ev = diagram(P.Scene(fps=30), chart, tmp_path, pld_ir)
    boxes = {}
    for k, shape in chart.vertices.items():
        f = 0 if k in first else 30
        points = ev.points(shape.node.key, f)[:, :2]
        lo, hi = boxes[k] = points.min(0), points.max(0)
        for side, sign, corner in (("lo", 1, lo), ("hi", -1, hi)):
            ink = ev.points(f"{side}.{k}", f).mean(0)[:2]
            assert np.all((ink - corner) * sign > .08)
    for (a, b), (c, d) in combinations(boxes.values(), 2):
        assert np.any((b+.08 < c) | (d+.08 < a))

    def pairs(state):
        return {(u, v) for u, targets in state.items() for v in targets}

    edges = pairs(first) | pairs(last)
    assert set(chart.edges) == set(chart.tips) == edges
    for edge in edges:
        f = 0 if edge in pairs(first) else 30
        path = ev.points(chart.edges[edge].node.key, f)
        for k, end in zip(edge, path[[0, -1], :2]):
            lo, hi = boxes[k]
            assert np.max(np.maximum(lo - end, end - hi)) == pytest.approx(0, abs=1e-6)
        tip = ev.points(chart.tips[edge].node.key, f)
        assert np.linalg.norm(tip - path[-1], axis=1).min() < 1e-6
        for pts in (sample(path), sample(tip)):
            for k, (lo, hi) in boxes.items():
                assert not np.any(np.all((pts > lo+1e-6) & (pts < hi-1e-6), axis=1)), (edge, k)
    # Three edges on the same side of a join need three distinct ports.
    ends = [ev.points(chart.edges[e].node.key, 15)[-1] for e in edges if e[1] == "done"]
    assert all(np.linalg.norm(a - b) > .13 for a, b in combinations(ends, 2))
    for f in range(61):
        t = min(f, 60 - f) / 30
        for handles, a, b in ((chart.vertices, first, last), (chart.labels, first, last),
                              (chart.edges, pairs(first), pairs(last)), (chart.tips, pairs(first), pairs(last))):
            for key, handle in handles.items():
                alpha = (1-t) * (key in a) + t * (key in b)
                assert ev.visible(handle.node.key, f) == (alpha > 0)
                assert float.fromhex(ev.node(handle.node.key, f)["opacity"]) == pytest.approx(alpha)
        for k in ("start", "done", "check"):
            np.testing.assert_allclose(ev.points(f"lo.{k}", f), ev.points(f"lo.{k}", 0), atol=1e-6)


def test_an_undirected_edge_can_be_described_from_either_end(release, pld_ir, tmp_path):
    from palladion.chart import Graph

    g = Graph({"a": ["b"], "b": ["a"], "c": []}, {"c": ["a"], "b": ["a"], "a": []}, key="cycle")
    ev = diagram(P.Scene(fps=30), g, tmp_path, pld_ir)
    assert len(g.edges) == 2 and not g.tips
    ab = g.edges["a", "b"].node.key
    assert all(ev.visible(ab, f) and float.fromhex(ev.node(ab, f)["opacity"]) == 1. for f in range(61))
    path = ev.points(ab, 0)
    for name, p in zip(("a", "b"), path[[0, -1]]):
        pts = ev.points(g.vertices[name].node.key, 0)
        center = pts.mean(0)
        r = np.linalg.norm(pts[0] - center)
        assert np.linalg.norm(p - center) == pytest.approx(r, abs=1e-6)


def test_dangling_targets_and_overlapping_layouts_fail_at_authoring(release):
    from palladion.chart import DiGraph

    with pytest.raises(ValueError, match="missing"):
        DiGraph({"A": ["missing"]})
    with pytest.raises(ValueError, match="overlap"):
        DiGraph({"A": ["B"], "B": []}, layout={"A": (0, 0, 0), "B": (.1, 0, 0)})


def test_keys_distinguish_a_name_from_another_nodes_role(release, pld_ir, tmp_path):
    from palladion.chart import DiGraph

    g = DiGraph({"a": ["a.body"], "a.body": ["a"]}, {"a": [], "a.body": []}, key="test")
    ev = diagram(P.Scene(fps=30), g, tmp_path, pld_ir)
    for k in g.vertices:
        assert ev.visible(g.vertices[k].node.key, 0)
    assert len(g.tips) == 2
    a, b = [ev.points(e.node.key, 0) for e in g.edges.values()]
    assert np.min(np.linalg.norm(a - b[::-1], axis=1)) > .15


def test_named_tree_layout_takes_its_root_from_the_author(release):
    from palladion.chart import Graph

    g = Graph({"a": ["b"], "b": ["c"], "c": []}, layout="tree", layout_config={"root_vertex": "b"})
    assert g.vertices["b"].get_bottom()[1] > max(g.vertices[k].get_top()[1] for k in ("a", "c"))


def test_wide_join_shafts_approach_the_tip_from_its_base(release):
    from palladion.chart import Flowchart

    join = Flowchart({**{k: ["sum"] for k in "abcde"}, "sum": []})
    for edge, link in join.edges.items():
        tip = join.tips[edge].get_vertices()[:, :2]
        head = tip[0]
        base = (tip[1] + tip[2]) / 2
        axis = head - base
        shaft = sample(link.points)
        t = (shaft - base) @ axis / (axis @ axis)
        behind_tip = (t >= 0) & (t < 1)
        distance = np.linalg.norm(shaft - base - t[:, None]*axis, axis=1)
        assert np.all(distance[behind_tip] <= (1 - t[behind_tip]) * .07 + 1e-6), edge
