"""Incidence in the evaluated package, including during a move."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.chart import DiGraph, Flowchart, Graph
from palladion.rate import linear

pytestmark = pytest.mark.usefixtures("release")
AB = "A", "B"
ROUND = {"A": (-2, 0, 0), "B": (2, 0, 0), "C": (0, 2, 0)}


def diagram(kind):
    if kind in ("right", "down"):
        return Flowchart({"A": ["B", "C"], "B": ["D"], "C": ["D"], "D": []}, direction=kind, key="f")
    if kind == "loop":
        return Flowchart({"A": ["B"], "B": ["A", "B", "C"], "C": []}, key="f")
    if kind == "chord":
        return DiGraph({"A": ["B"], "B": ["A"], "C": ["A"]}, layout=ROUND, key="f")
    return Graph({"A": ["B"], "B": ["C"], "C": []}, layout=ROUND, key="f")


def pair(f, k):
    return P.VGroup(f.vertices[k], f.labels[k])


def gap(shape, end):
    # Sample the actual outline; use distance to each short segment, not
    # to the samples (a face may be long).
    t = np.linspace(0, 1, 41)
    u = 1 - t
    pts = np.stack([u**3, 3*t*u*u, 3*t*t*u, t**3], axis=1) @ shape.reshape(-1, 4, 3)
    d, v = np.diff(pts, axis=1), end - pts[:, :-1]
    a = np.clip((d*v).sum(-1) / np.maximum((d*d).sum(-1), 1e-15), 0., 1.)
    return np.min(np.linalg.norm(v - a[..., None]*d, axis=-1))


def attached(ev, f, frame, keys=None):
    def pts(h):
        return ev.points((keys or {}).get(h, h.node.key), frame)

    for edge, link in f.edges.items():
        path = pts(link)
        for k, end in zip(edge, path[[0, -1]]):
            assert gap(pts(f.vertices[k]), end) < .01, (frame, edge, k, end)
        if f.tips:
            tip = pts(f.tips[edge])
            np.testing.assert_allclose(tip[0], path[-1], atol=1e-6)
            axis, into = tip[0] - (tip[4] + tip[8]) / 2, path[-1] - path[-2]
            assert axis @ into > .999 * np.linalg.norm(axis) * np.linalg.norm(into), (frame, edge)


@pytest.fixture
def run(tmp_path, pld_ir):
    def evaluate(f, *items):
        scene = P.Scene(fps=10)
        scene.add(f)
        scene.timeline = P.Sequential(*items, P.Wait(.1))
        return _run(scene, tmp_path, pld_ir)
    return evaluate


@pytest.mark.parametrize("kind", ["down", "right", "loop", "chord", "undirected"])
def test_one_or_both_ends_repositioned(kind, run):
    f = diagram(kind)
    pair(f, "B").shift((.4, -.2, 0))
    f.scale(.8).rotate(.3).shift(P.UP)
    b = f.vertices["B"]
    ev = run(f, P.Parallel(pair(f, "B").animate.shift(2*P.RIGHT), f.vertices["A"].animate.shift(P.UP)),
             b.animate.scale(1.3), b.animate.move_to(2*P.DOWN))
    for frame in range(0, 31, 5):
        attached(ev, f, frame)
    if kind == "chord":
        a, b = [ev.points(f.edges[e].node.key, 5) for e in (AB, AB[::-1])]
        assert np.linalg.norm(a[0] - b[-1]) == pytest.approx(.24 * .8, abs=1e-6)


@pytest.mark.parametrize("kind", ["chord", "right"])
def test_only_a_vertex_moved_before_the_timeline_and_its_copy(kind, run):
    f = diagram(kind)
    g = f.copy()
    for i, m in enumerate(g.get_family()):
        if m.node is not None:
            m.node.key = f"g.{i}"
    pair(g, "B").shift(P.DOWN).scale(1.25)
    ev = run(P.VGroup(f, g))
    attached(ev, f, 0)
    attached(ev, g, 0)
    assert np.linalg.norm(ev.points(g.edges[AB].node.key, 0) - ev.points(f.edges[AB].node.key, 0)) > .1


@pytest.mark.parametrize("kind", ["chord", "right"])
def test_undisturbed_chart_keeps_its_plain_paths(kind, run):
    f = diagram(kind).scale(.6).rotate(.4).shift(P.RIGHT)
    ev = run(f, f.animate.shift(P.UP).scale(1.2), P.Rotate(f, .4))
    for frame in (0, 5, 10, 15, 20):
        attached(ev, f, frame)
        assert all(ev.node(h.node.key, frame)["geometry"]["kind"] == "PathResource"
                   for h in (*f.edges.values(), *f.tips.values()))


def test_returning_motion_and_repeated_accents_after_rotation(run):
    f = diagram("down")
    b = f.vertices["B"]
    ev = run(f, f.animate.scale(.7).shift(P.UP), P.Rotate(f, .4), P.Indicate(b), P.Indicate(b),
             b.animate(rate_func=P.there_and_back).shift(P.RIGHT))
    for frame in range(0, 51, 5):
        attached(ev, f, frame)


@pytest.mark.parametrize("grid", [False, True])
@pytest.mark.parametrize("member", [False, True])
def test_scaled_in_layout(grid, member, run, tmp_path):
    f = diagram("down")
    box = P.Grid(f, P.Dot(), columns=2) if grid else P.Flex(f, P.Dot())
    from palladion.client import Client, Roots
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        (f if member else box).scale(.8)
    ev = run(box, box.animate.shift(P.RIGHT))
    for frame in (0, 5, 10):
        attached(ev, f, frame)
        assert ev.node(f.edges[AB].node.key, frame)["geometry"]["kind"] == "PathResource"


@pytest.mark.parametrize("how", ["translation", "updater", "always", "path"])
def test_live_vertex(how, run):
    f = diagram("loop")
    b = f.vertices["B"]
    if how == "translation":
        t = P.ValueTracker(0.)
        b.node.translation = (t.value, 0., 0.)
        motion = t.animate.set_value(2.)
    elif how == "updater":
        b.add_updater(lambda m, dt: m.shift(dt * P.RIGHT))
        motion = P.Wait(1.)
    elif how == "always":
        dot = P.Dot(b.get_center())
        b.always.move_to(dot)
        f.add(dot)
        motion = dot.animate.shift(P.RIGHT)
    else:
        motion = P.MoveAlongPath(b, P.Line(b.get_center(), P.RIGHT), run_time=1)
    ev = run(f, motion)
    for frame in (0, 5, 10):
        attached(ev, f, frame)
    assert np.linalg.norm(ev.points(b.node.key, 10) - ev.points(b.node.key, 0)) > 1.


def test_topology_before_and_after_move(run):
    f = Flowchart({"A": ["B"], "B": []}, {"A": ["B"], "B": ["C"], "C": []},
                  {"A": [], "B": ["C"], "C": []}, key="f")
    ev = run(f, f.advance(), pair(f, "B").animate.shift(P.RIGHT), f.advance())
    for frame in range(0, 31, 5):
        attached(ev, f, frame)
    assert not ev.visible(f.edges[AB].node.key, 30)
    assert ev.visible(f.edges["B", "C"].node.key, 30)


@pytest.mark.parametrize("effect", [P.Create, P.FadeIn])
def test_intro_and_repaint_while_moving(effect, run):
    f = diagram("chord")
    tip = f.tips[AB].set_color(P.RED)
    ev = run(f, P.Parallel(effect(f.edges[AB]), f.vertices["B"].animate.shift(P.UP),
                           tip.animate.set_color(P.BLUE)))
    if effect == P.Create:
        # The link is explicitly trimmed. The independent head stays
        # at the far port; halfway through, only half the shaft is ink.
        path = ev.points(f.edges[AB].node.key, 5)
        end = ev.points(tip.node.key, 5)[0]
        assert gap(ev.points(f.vertices["A"].node.key, 5), path[0]) < .01
        assert gap(ev.points(f.vertices["B"].node.key, 5), end) < .01
        np.testing.assert_allclose(path[-1], (path[0] + end)/2, atol=1e-6)
    else:
        for frame in (0, 5):
            attached(ev, f, frame)
    attached(ev, f, 10)
    assert ev.prop(tip.node.key, "fill_color", 10) != ev.prop(tip.node.key, "fill_color", 0)


def test_constant_points_proof_does_not_serve_a_stale_end():
    f = diagram("chord")
    s = P.Scene(fps=10)
    s.add(f, P.Dot(f.edges[AB].live.get_end()))
    s.timeline = f.vertices["B"].animate.shift(P.UP)
    with pytest.raises(NotImplementedError, match="get_end.*constant geometry"):
        s.to_wire()


def test_explicit_link_and_tip_edits_stay_the_authors(run):
    f = diagram("right")
    link, tip = f.edges[AB], f.tips[AB]
    link.shift(P.DOWN)
    ev = run(f, tip.animate.shift(P.UP))
    np.testing.assert_allclose(ev.points(link.node.key, 10), link.points, atol=1e-6)
    np.testing.assert_allclose(ev.points(tip.node.key, 10), tip.points + P.UP, atol=1e-6)


@pytest.mark.parametrize("how", [P.Transform, P.FadeTransform, P.ReplacementTransform])
@pytest.mark.parametrize("kind", ["chord", "down"])
def test_moving_a_vertex_through_a_handover(how, kind, run):
    f = diagram(kind)
    b = f.vertices["B"]
    other = b.copy().shift(2*P.UP)
    other.node.key = "new"
    ev = run(f, how(b, other, key="move"))
    for frame in (0, 5, 10):
        key = "move.morph" if how != P.FadeTransform else b.node.key
        if frame == 10 and how != P.Transform:
            key = "new"
        attached(ev, f, frame, {b: key})


@pytest.mark.parametrize("kind", ["chord", "down"])
def test_replacing_chart_with_moved_copy(kind, run):
    f = diagram(kind)
    g = f.copy()
    pair(g, "B").shift(2*P.UP + 4*P.LEFT if kind == "chord" else 3*P.UP)
    members = [m for m in f.get_family() if m.node is not None and m.get_num_points()]
    for i, m in enumerate(g.get_family()):
        if m.node is not None:
            m.node.key = f"g.{i}"
    ev = run(f, P.ReplacementTransform(f, g, key="move", rate_func=linear))
    for frame in (0, 5, 9):
        attached(ev, f, frame, {m: f"move.morph.{i}" for i, m in enumerate(members)})
    attached(ev, g, 10)


@pytest.mark.parametrize("how", [P.ReplacementTransform, P.FadeTransform])
def test_body_and_label_replaced_as_one(how, run):
    f = diagram("down")
    group = pair(f, "B")
    g = group.copy().shift(P.RIGHT)
    g[0].node.key = "new"
    ev = run(f, P.Wait(.2), how(group, g, key="move"), P.Wait(.3))
    moving = "move.morph.0" if how == P.ReplacementTransform else f.vertices["B"].node.key
    for frame, key in ((0, f.vertices["B"].node.key), (2, moving), (7, moving), (12, "new")):
        attached(ev, f, frame, {f.vertices["B"]: key})


def test_morph_samples_live_shaft_at_start(run):
    f = diagram("chord")
    link = f.edges[AB]
    other = link.copy().shift(P.DOWN)
    other.node.key = "new"
    ev = run(f, f.vertices["B"].animate.shift(P.UP), P.ReplacementTransform(link, other, key="move"))
    attached(ev, f, 10, {link: "move.morph"})


def test_coincident_centres_do_not_break_the_drawing(run):
    f = diagram("chord")
    ev = run(f, f.vertices["B"].animate.move_to(ROUND["A"]))
    for frame in (0, 5, 10):
        attached(ev, f, frame)


def test_shift_user_example_as_played(tmp_path, pld_ir):
    f = diagram("down")
    s = P.Scene(fps=10)
    s.add(f)
    s.play(pair(f, "B").animate.shift(2*P.RIGHT))
    s.play(P.Indicate(f.vertices["B"]))
    s.play(P.Indicate(f.vertices["B"]))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    for frame in range(0, 31, 5):
        attached(ev, f, frame)


def test_dashes_are_cut_from_the_live_shaft(run):
    from palladion.core import Dash

    f = diagram("chord")
    f.edges[AB].node.dash = Dash(count=4, ratio=.5)
    ev = run(f, f.vertices["B"].animate.shift(P.UP))
    for frame in (0, 5, 10):
        line = ev.points(f.edges[AB].node.key, frame)
        assert len(line) == 16
        attached(ev, f, frame)


@pytest.mark.parametrize("morph", [False, True])
def test_an_unrelated_outline_is_not_clipped_as_a_circle(morph):
    f = diagram("chord")
    b = f.vertices["B"]
    s = P.Scene(fps=10)
    s.add(f)
    if morph:
        s.timeline = P.Transform(b, P.Triangle())
    else:
        b.set_points_as_corners([P.LEFT, P.UP, P.RIGHT, P.LEFT])
    with pytest.raises(NotImplementedError, match=r"vertex 'B'.*outline.*shift"):
        s.to_wire()
