"""A link ends on its vertices after one of them is moved, or the move is refused by name.

Incidence is read from the package's evaluated geometry at every frame."""

import copy

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.chart import DiGraph, Flowchart, Graph
from palladion.chart.tests.test_graph import sample
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.rate import linear
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = needs_daemon

ROUND = {"A": (-2, 0, 0), "B": (2, 0, 0), "C": (0, 2, 0)}
CHARTS = {
    "flowchart": lambda: Flowchart({"A": ["B", "C"], "B": ["D"], "C": ["D"], "D": []}, key="f"),
    "sideways": lambda: Flowchart({"A": ["B", "C"], "B": ["D"], "C": ["D"], "D": []}, direction="right", key="f"),
    "back edge and loop": lambda: Flowchart({"A": ["B"], "B": ["A", "B", "C"], "C": []}, key="f"),
    "reciprocal": lambda: DiGraph({"A": ["B"], "B": ["A"], "C": ["A"]}, layout=ROUND, key="f"),
    "undirected": lambda: Graph({"A": ["B"], "B": ["C"], "C": []}, layout=ROUND, key="f"),
}


def pair(f, k):
    return P.VGroup(f.vertices[k], f.labels[k])


def build(f, tmp_path, pld_ir, *items, scene=None):  # noqa: F811
    s = scene or P.Scene(fps=30)
    if scene is None:
        s.add(f)
    s.timeline = P.Sequential(*items, P.Wait(1 / 30))
    return _run(s, tmp_path, pld_ir)


def gap(shape, p):
    """How far `p` is from a vertex's outline."""
    return np.linalg.norm(sample(shape) - p[:2], axis=1).min()


def attached(ev, f, frame=0, tol=2e-2, edges=None):
    for edge in edges or f.edges:
        path = ev.points(f.edges[edge].node.key, frame)
        for k, end in zip(edge, path[[0, -1]]):
            assert gap(ev.points(f.vertices[k].node.key, frame), end) < tol, (frame, edge, k)
        if f.tips:
            tip = ev.points(f.tips[edge].node.key, frame)
            np.testing.assert_allclose(tip[0], path[-1], atol=1e-5)
            axis, into = tip[0] - tip[4:7].mean(0), path[-1] - path[-2]
            assert axis @ into > .9 * np.linalg.norm(axis) * np.linalg.norm(into), edge


@pytest.mark.parametrize("make", CHARTS.values(), ids=CHARTS)
@pytest.mark.parametrize("move", [(.6, 0, 0), (0, -.4, 0), (.3, -.3, 0)])
def test_links_follow_a_vertex_moved_before_the_timeline(make, move, measured, pld_ir, tmp_path):  # noqa: F811
    f, plain = make(), make()
    pair(f, "B").shift(move)
    ev = build(f, tmp_path, pld_ir)
    attached(ev, f)
    np.testing.assert_allclose(f.vertices["B"].get_center(), plain.vertices["B"].get_center() + move, atol=1e-9)
    for edge, link in f.edges.items():
        np.testing.assert_allclose(link.points, ev.points(link.node.key, 0), atol=1e-6)  # Python reads the same link
        if "B" not in edge:
            np.testing.assert_array_equal(link.points, plain.edges[edge].points)


@pytest.mark.parametrize("make", CHARTS.values(), ids=CHARTS)
def test_the_order_of_whole_and_single_moves_does_not_matter(make, measured, pld_ir, tmp_path):  # noqa: F811
    d = np.array([.4, -.2, 0])
    f, g, h = make(), make(), make()
    f.scale(.8, about_point=P.ORIGIN).rotate(.5, about_point=P.ORIGIN).shift(P.UP)
    g.scale(.8, about_point=P.ORIGIN).rotate(.5, about_point=P.ORIGIN).shift(P.UP)
    turn = np.array([[np.cos(.5), -np.sin(.5), 0], [np.sin(.5), np.cos(.5), 0], [0, 0, 1]])
    g.vertices["B"].shift(turn @ d * .8)
    h.vertices["B"].shift(d)
    P.VGroup(h, P.Dot()).scale(.8, about_point=P.ORIGIN).rotate(.5, about_point=P.ORIGIN).shift(P.UP)
    for e in g.edges:
        np.testing.assert_allclose(g.edges[e].points, h.edges[e].points, atol=1e-9)
    g.vertices["B"].shift(-turn @ d * .8)  # and back
    for e in g.edges:
        np.testing.assert_allclose(g.edges[e].points, f.edges[e].points, atol=1e-9)
    attached(build(h, tmp_path, pld_ir), h)


def test_moving_the_whole_chart_changes_no_bit_of_its_links(measured):
    f = CHARTS["flowchart"]()
    before = {e: link.points.copy() for e, link in f.edges.items()}
    f.shift((.3, .7, 0))
    for e, link in f.edges.items():
        np.testing.assert_array_equal(link.points, before[e] + (.3, .7, 0))


@pytest.mark.parametrize("name", CHARTS)
def test_an_edit_that_reaches_the_vertices_before_the_links_is_still_the_whole_charts(name, measured):
    f, g = CHARTS[name](), CHARTS[name]()
    f.shift((.3, .7, 0)).scale(1.3, about_point=P.ORIGIN)
    parts = P.VGroup(*g.vertices.values(), *g.labels.values(), *g.tips.values(), *g.edges.values())
    parts.shift((.3, .7, 0)).scale(1.3, about_point=P.ORIGIN)
    for e, link in f.edges.items():
        np.testing.assert_allclose(g.edges[e].points, link.points, atol=1e-9)
        if g.tips:
            np.testing.assert_allclose(g.tips[e].points, f.tips[e].points, atol=1e-9)


def test_the_alternative_works_between_the_stages_of_a_chart(measured, pld_ir, tmp_path):  # noqa: F811
    f = Flowchart({"A": ["B"], "B": []}, {"A": ["B"], "B": ["C"], "C": []}, key="f")
    g = f.copy()
    for k, shape in g.vertices.items():
        shape.node.key = f"g.{k}"
    for e, link in g.edges.items():
        link.node.key, g.tips[e].node.key = f"g.{e}", f"g.tip.{e}"
    pair(g, "B").shift(.5 * P.RIGHT)
    s = P.Scene(fps=30)
    s.add(refused := Flowchart({"A": ["B"], "B": []}, {"A": [], "B": []}))
    s.timeline = pair(refused, "B").animate.shift(P.RIGHT)
    with pytest.raises(NotImplementedError, match=r"stages.*Parallel\(FadeOut\(chart\), FadeIn\(new\)\)"):
        s.to_wire()
    ev = build(f, tmp_path, pld_ir, P.Parallel(P.FadeOut(f, run_time=.2), P.FadeIn(g, run_time=.2)),
               g.advance(run_time=.2))
    last = len(ev.frames) - 1
    assert ev.visible("g.C", last)
    attached(ev, g, last)


def test_a_resized_vertex_keeps_its_links_at_its_edge(measured, pld_ir, tmp_path):  # noqa: F811
    for k, name in enumerate(("flowchart", "reciprocal")):
        f = CHARTS[name]()
        f.vertices["B"].scale(1.2)
        (tmp_path / str(k)).mkdir()
        attached(build(f, tmp_path / str(k), pld_ir), f)


def test_several_vertices_may_pass_each_other_while_being_placed(measured, pld_ir, tmp_path):  # noqa: F811
    """What a link crosses is asked of the finished picture, not between two statements."""
    f = Graph({"A": ["B"], "B": [], "C": []}, layout=ROUND, key="f")
    pair(f, "C").shift(2 * P.DOWN)  # onto the link
    pair(f, "C").shift(2 * P.DOWN)  # and past it
    attached(build(f, tmp_path, pld_ir), f)


@pytest.mark.parametrize("name, k, move, what", [
    ("undirected", "C", (0, -2, 0), r"link \('A', 'B'\).*'C'"),
    ("flowchart", "B", (0, 4, 0), r"link \('A', 'B'\)"),
])
def test_a_link_no_route_is_known_for_is_refused_by_name(name, k, move, what, measured):
    f = CHARTS[name]()
    pair(f, k).shift(move)
    s = P.Scene(fps=30)
    s.add(f)
    with pytest.raises(NotImplementedError, match=what + ".*(layout|direction)="):
        s.to_wire()


def test_a_vertex_of_another_shape_or_live_position_is_refused(measured):
    dot = P.Dot(3 * P.RIGHT)
    for change in (lambda b: b.set_points_as_corners([P.LEFT, P.UP, P.RIGHT, P.LEFT]),
                   lambda b: b.move_to(dot.live.get_center())):
        f = CHARTS["flowchart"]()
        change(f.vertices["B"])
        s = P.Scene(fps=30)
        s.add(f)
        with pytest.raises(NotImplementedError, match="link.*vertex 'B'"):
            s.to_wire()
    f = CHARTS["flowchart"]()
    f.move_to(dot.live.get_center())  # the whole chart may
    s = P.Scene(fps=30)
    s.add(dot, f)
    s.to_wire()


def test_a_link_adjusted_alone_and_a_label_moved_alone_stay_the_authors(measured):
    f = CHARTS["flowchart"]()
    link, at = f.edges["A", "B"], f.edges["A", "B"].points.copy()
    link.shift(.1 * P.UP)
    f.labels["B"].shift(P.RIGHT)
    f.shift(P.LEFT)
    np.testing.assert_allclose(link.points, at + .1 * P.UP + P.LEFT, atol=1e-12)
    s = P.Scene(fps=30)
    s.add(f)
    s.to_wire()


def test_a_copy_follows_its_own_vertices(measured):
    f = CHARTS["flowchart"]()
    pair(f, "B").shift(.3 * P.RIGHT)
    before = f.edges["A", "B"].points.copy()
    for g in (f.copy(), copy.deepcopy(f)):
        pair(g, "B").shift(.3 * P.RIGHT)
        assert g.edges["A", "B"].points[-1, 0] == pytest.approx(before[-1, 0] + .3)
        np.testing.assert_array_equal(f.edges["A", "B"].points, before)
    f.vertices["B"].copy().shift(P.UP)  # one vertex's copy is no vertex of the chart
    np.testing.assert_array_equal(f.edges["A", "B"].points, before)


# -- on the timeline ------------------------------------------------------------------------
MOVES = {
    "shift": lambda f: pair(f, "B").animate.shift(2 * P.RIGHT),
    "body alone": lambda f: f.vertices["B"].animate.shift(2 * P.RIGHT),
    "scale": lambda f: f.vertices["B"].animate.scale(1.5),
    "shrunk to nothing": lambda f: P.ShrinkToCenter(f.vertices["B"]),
    "with one link": lambda f: P.VGroup(f.vertices["B"], f.edges["A", "B"], f.tips["A", "B"]).animate.shift(P.RIGHT),
    "path": lambda f: P.MoveAlongPath(f.vertices["B"], P.Line(f.vertices["B"].get_center(), P.RIGHT)),
    "transform": lambda f: P.Transform(f.vertices["B"], f.vertices["B"].copy().shift(P.RIGHT)),
    "replacement": lambda f: P.ReplacementTransform(pair(f, "B"), pair(f, "B").copy().shift(P.RIGHT)),
    "together, apart": lambda f: P.AnimationGroup(*(m.animate.shift(P.RIGHT) for m in f.vertices.values())),
}


@pytest.mark.parametrize("make", MOVES.values(), ids=MOVES)
def test_an_animated_move_of_one_vertex_is_refused_with_the_alternative(make, measured):
    f = CHARTS["flowchart"]()
    s = P.Scene(fps=30)
    s.add(f)
    s.timeline = P.Sequential(P.Wait(.1), make(f))
    with pytest.raises(NotImplementedError, match=r"test_moved_vertex.py:\d+.*Flowchart 'f'.*link.*"
                                                  r"before the timeline.*ReplacementTransform"):
        s.to_wire()


def test_an_updater_on_one_vertex_is_refused(measured):
    f = CHARTS["flowchart"]()
    f.vertices["B"].add_updater(lambda m, dt: m.shift(dt * P.RIGHT))
    s = P.Scene(fps=30)
    s.add(f)
    s.timeline = P.Wait(.2)
    with pytest.raises(NotImplementedError, match="'B'.*link"):
        s.to_wire()


@pytest.mark.parametrize("name", CHARTS)
def test_the_named_alternative_carries_every_link(name, measured, pld_ir, tmp_path):  # noqa: F811
    f = CHARTS[name]()
    g = f.copy()
    pair(g, "B").shift((.6, -.2, 0))
    move = P.ReplacementTransform(f, g, run_time=.4, rate_func=linear, key="move")
    names = [m for m in f.get_family() if m.node is not None and m.get_num_points()]
    ev = build(f, tmp_path, pld_ir, move)
    where = {id(m): f"move.morph.{i}" for i, m in enumerate(names)}
    for frame in range(1, 12):
        for edge, link in f.edges.items():
            path = ev.points(where[id(link)], frame)
            for k, end in zip(edge, path[[0, -1]]):
                assert gap(ev.points(where[id(f.vertices[k])], frame), end) < .06, (frame, edge, k)


KEPT = {
    "the whole": lambda f: f.animate.shift(P.RIGHT).scale(.8),
    "in a group": lambda f: P.VGroup(P.VGroup(f)).animate.shift(P.RIGHT),
    "turned": lambda f: P.Rotate(f, .4),
    "advance": lambda f: P.Parallel(f.advance(), f.animate.shift(P.RIGHT)),
    "indicate": lambda f: P.Indicate(f.vertices["B"]),
    "wiggle": lambda f: P.Wiggle(f.vertices["B"]),
    "wave": lambda f: P.ApplyWave(f.vertices["B"]),
    "there and back": lambda f: f.vertices["B"].animate(rate_func=P.there_and_back).shift(.2 * P.UP),
    "entrances": lambda f: P.Parallel(*(P.FadeIn(m, shift=P.UP, run_time=.1 * (i + 1)) for i, m in enumerate(f))),
    "grow": lambda f: P.GrowFromCenter(f.vertices["B"]),
    "exit": lambda f: P.FadeOut(pair(f, "B"), shift=P.DOWN),
    "colour": lambda f: f.vertices["B"].animate.set_fill(P.RED),
    "colour by morph": lambda f: P.Transform(f.vertices["B"], f.vertices["B"].copy().set_color(P.RED)),
    "label": lambda f: f.labels["B"].animate.shift(.1 * P.UP),
}


@pytest.mark.parametrize("make", KEPT.values(), ids=KEPT)
def test_what_leaves_the_links_attached_still_builds(make, measured, pld_ir, tmp_path):  # noqa: F811
    f = Flowchart({"A": ["B"], "B": []}, {"A": ["B"], "B": ["C"], "C": []}, key="f")
    ev = build(f, tmp_path, pld_ir, make(f))
    last = len(ev.frames) - 1
    if ev.visible(f.vertices["B"].node.key, last) and ev.visible(f.edges["A", "B"].node.key, last):
        attached(ev, f, last, edges=[("A", "B")])


def test_a_vertex_with_no_link_and_a_link_the_author_drives_may_move(measured):
    f = Graph({"A": ["B"], "B": [], "C": []}, layout=ROUND, key="f")
    s = P.Scene(fps=30)
    s.add(f)
    end = P.RIGHT * 3
    s.timeline = P.Sequential(pair(f, "C").animate.shift(P.UP),
                              P.Parallel(pair(f, "B").animate.shift(P.RIGHT),
                                         f.edges["A", "B"].animate.put_start_and_end_on(P.LEFT, end)))
    s.to_wire()
