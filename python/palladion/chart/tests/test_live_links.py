"""Incidence in the evaluated package, including during a move."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.chart import DiGraph, Flowchart, Graph
from palladion.chart import links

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


def test_explicit_link_and_tip_edits_stay_the_authors(run):
    f = diagram("right")
    link, tip = f.edges[AB], f.tips[AB]
    link.shift(P.DOWN)
    ev = run(f, tip.animate.shift(P.UP))
    np.testing.assert_allclose(ev.points(link.node.key, 10), link.points, atol=1e-6)
    np.testing.assert_allclose(ev.points(tip.node.key, 10), tip.points + P.UP, atol=1e-6)


def test_a_change_of_shape_takes_the_live_shaft_as_it_stands_at_its_start(run):
    f = diagram("chord")
    link = f.edges[AB]
    other = link.copy().shift(P.DOWN)
    other.node.key = "new"
    ev = run(f, f.vertices["B"].animate.shift(P.UP), P.ReplacementTransform(link, other))
    attached(ev, f, 10, {link: "new"})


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


@pytest.mark.parametrize("kind", ["undirected", "chord", "down"])
@pytest.mark.parametrize("group", ["body", "shaft", "tip", "lag"])
@pytest.mark.parametrize("verb", ["shift", "scale", "rotate", "stretch"])
def test_placement_matrix(kind, group, verb, run):
    f = diagram(kind)
    b = f.vertices["B"]
    b.stretch(1.6, 0).flip().rotate(.32)
    tips = [f.tips[AB]] if f.tips else []
    marks = {"body": [], "shaft": [f.edges[AB]], "tip": tips, "lag": [f.edges[AB], *tips]}
    target = P.VGroup(b, *marks[group])
    args = {"shift": (P.UP,), "scale": (1.4,), "rotate": (.6,), "stretch": (1.45, 1)}
    motion = getattr(target.animate(lag_ratio=.3 if group == "lag" else 0), verb)(*args[verb])
    ev = run(f, P.Wait(.1), motion)
    for frame in (0, 3, 6, 9, 11):
        attached(ev, f, frame)


def unchanged(s, monkeypatch):
    def wire():  # the same source line: setup the compile generates carries provenance
        return s.to_wire()

    actual = wire()
    monkeypatch.setattr(links, "settle", lambda *args: None)
    assert wire() == actual


@pytest.mark.parametrize("how", [P.Transform, P.FadeTransform, P.ReplacementTransform])
@pytest.mark.parametrize("subject", ["body", "pair", "chart", "wrapped"])
def test_morph_keeps_authored_links(how, subject, monkeypatch):
    f = diagram("chord")
    h = {"body": f.vertices["B"], "pair": pair(f, "B"), "chart": f, "wrapped": P.VGroup(f)}[subject]
    target = h.copy().shift(P.UP)
    f.vertices["B"].shift(P.LEFT)
    s = P.Scene(fps=10)
    s.add(f)
    s.timeline = P.Sequential(how(h, target), P.Wait(.1))
    unchanged(s, monkeypatch)


@pytest.mark.parametrize("morph", [False, True])
def test_an_unrelated_outline_keeps_authored_links(morph, monkeypatch):
    f = diagram("chord")
    b = f.vertices["B"]
    s = P.Scene(fps=10)
    s.add(f)
    if morph:
        s.timeline = P.Transform(b, P.Triangle())
    else:
        b.set_points_as_corners([P.LEFT, P.UP, P.RIGHT, P.LEFT])
    unchanged(s, monkeypatch)


@pytest.mark.parametrize("scale", [False, True])
def test_shared_motion_then_body_transform_builds(scale, run):
    f = diagram("chord")
    b = f.vertices["B"]
    run(f, f.animate.scale(1.2) if scale else P.Rotate(f, .5), P.Transform(b, b.copy().shift(P.RIGHT)))


@pytest.mark.parametrize("highlight", [False, True])
def test_layout_measures_the_authored_route(highlight, run):
    f = diagram("down")
    b = f.vertices["B"]
    ev = run(P.Flex(P.Dot(), f), P.Indicate(b) if highlight else b.animate.shift(P.RIGHT))
    for frame in (0, 5, 10):
        assert ev.node(f.edges[AB].node.key, frame)["geometry"]["kind"] == "PathResource"


@pytest.mark.parametrize("tip", [False, True])
def test_detached_mark_can_rejoin(tip, tmp_path, pld_ir):
    f = diagram("down")
    mark = (f.tips if tip else f.edges)[AB]
    f.remove(mark)
    s = P.Scene(fps=10)
    s.add(f)
    s.timeline = P.Sequential(f.vertices["B"].animate.shift(P.UP), P.Wait(.1))
    assert s.to_wire() == s.to_wire()
    f.add(mark)
    assert s.to_wire() == s.to_wire()
    attached(_run(s, tmp_path, pld_ir), f, 5)


@pytest.mark.parametrize("group", [False, True])
def test_marks_do_not_need_the_chart_in_the_tree(group, tmp_path, pld_ir):
    f = diagram("chord")
    s = P.Scene(fps=10)
    s.add(*([P.VGroup(*f)] if group else f))
    s.play(f.vertices["B"].animate.shift(P.UP))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    for frame in (0, 3, 7, 10):
        attached(ev, f, frame)


@pytest.mark.parametrize("kind", ["down", "chord"])
def test_flip_after_overlapping_additive_translation(kind, run):
    from palladion.timeline.animation import Animation

    class Nudge(Animation):
        def _write_clips(self, compiler, interval):
            compiler.tween(self.mobject.node, "translation", to=(.6, 0., 0.), additive=True,
                           during=compiler.clock(self))

    f = diagram(kind)
    b = f.vertices["B"]
    ev = run(f, P.Parallel(b.animate.shift(P.UP), Nudge(b)), b.animate.flip())
    for frame in (0, 2, 5, 8, 10, 13, 15, 17, 20):
        attached(ev, f, frame)


@pytest.mark.parametrize("kind", ["down", "chord"])
def test_crop_still_invalidates_a_live_point_read(kind):
    f = diagram(kind)
    s = P.Scene(fps=10)
    shaft = f.edges[AB]
    s.add(f, P.Dot(shaft.live.get_end()))
    s.timeline = P.Parallel(f.vertices["B"].animate.shift(P.UP), P.Create(shaft))
    with pytest.raises(NotImplementedError, match="get_end.*trim"):
        s.to_wire()


def test_link_does_not_introduce_a_dependency_cycle(run):
    f = diagram("chord")
    b, link = f.vertices["B"], f.edges[AB]
    original = link.points
    b.always.move_to(link)
    ev = run(f, P.Wait(.2))
    np.testing.assert_allclose(ev.points(link.node.key, 1), original, atol=1e-6)


def test_whole_chart_stagger(run):
    f = diagram("chord")
    # A Text owns its glyphs and cannot participate in a stagger.
    drawing = P.VGroup(*f.edges.values(), *f.tips.values(), *f.vertices.values())
    ev = run(f, drawing.animate(lag_ratio=.3).shift(P.UP))
    for frame in (0, 2, 5, 8, 10):
        attached(ev, f, frame)


def test_reciprocal_lane_survives_a_common_reflection(run):
    f = diagram("chord").flip()
    first = f.edges[AB].points
    ev = run(f, f.vertices["B"].animate.shift(P.UP))
    np.testing.assert_allclose(ev.points(f.edges[AB].node.key, 0), first, atol=1e-6)


@pytest.mark.parametrize("when", ["base", "play"])
@pytest.mark.parametrize("tip", [False, True])
def test_moving_link_reads_name_the_dependency(when, tip):
    f = diagram("chord")
    mark = (f.tips if tip else f.edges)[AB]
    assert len(mark.points) and mark.get_arc_length() > 0
    s = P.Scene(fps=10)
    s.add(f)
    if when == "play":
        s.play(f.vertices["B"].animate.shift(P.UP))
    else:
        f.vertices["B"].shift(P.UP)
    for name in ("get_end", "get_start", "get_anchors", "point_from_proportion", "get_arc_length",
                 "points", "width", "get_center", "copy"):
        with pytest.raises(NotImplementedError, match=rf"{name}.*vertex 'B'.*live.get_center"):
            value = getattr(mark, name)
            if callable(value):
                value(.5) if name == "point_from_proportion" else value()
    assert mark.get_color() is not None
    assert f.copy().vertices["B"] is not f.vertices["B"]


@pytest.mark.parametrize("kind", ["down", "chord"])
def test_live_box_follows_a_moving_shaft(kind, run):
    f = diagram(kind)
    link = f.edges[AB]
    dot = P.Dot(link.live.get_center(), key="center")
    label = P.Dot(key="label")
    label.always.next_to(link, P.RIGHT, buff=.2)
    ev = run(P.VGroup(f, dot, label), f.vertices["B"].animate.shift(P.UP))
    for frame in (0, 3, 6, 10):
        attached(ev, f, frame)
        path = ev.points(link.node.key, frame)
        anchors = path.reshape(-1, 4, 3)[:, [0, -1]].reshape(-1, 3)
        center = (anchors.min(0) + anchors.max(0))/2
        np.testing.assert_allclose(ev.points("center", frame)[::4].mean(0), center, atol=1e-6)
        label_pts = ev.points("label", frame)
        assert label_pts[:, 0].min() == pytest.approx(anchors[:, 0].max() + .2, abs=1e-6)
        assert label_pts[:, 1].mean() == pytest.approx(center[1], abs=1e-6)


@pytest.mark.parametrize("moved", ["base", "play"])
def test_live_point_read_cannot_keep_the_old_coordinates(moved):
    f = diagram("chord")
    s = P.Scene(fps=10)
    s.add(f, P.Dot(f.edges[AB].live.get_end()))
    if moved == "play":
        s.play(f.vertices["B"].animate.shift(P.UP))
    else:
        f.vertices["B"].shift(P.UP)
    with pytest.raises(NotImplementedError, match="get_end.*constant geometry"):
        s.to_wire()


def test_base_placement_after_read_is_caught_at_hand_over():
    f = diagram("chord")
    s = P.Scene(fps=10)
    s.add(f, P.Dot(f.edges[AB].get_end()))
    f.vertices["B"].shift(P.UP)
    with pytest.raises(NotImplementedError, match="get_end.*vertex 'B'"):
        s.to_wire()


@pytest.mark.parametrize("tip", [False, True])
def test_split_mark_keeps_authored_subpaths(tip, run):
    f = diagram("down")
    mark = (f.tips if tip else f.edges)[AB]
    path = mark.points.copy()
    path[4] += .25*P.UP
    mark.set_anchors_and_handles(*(path[i::4] for i in range(4)))
    ev = run(f, f.vertices["B"].animate.shift(P.UP))
    for frame in (0, 5, 10):
        np.testing.assert_allclose(ev.points(mark.node.key, frame), path, atol=1e-6)


@pytest.mark.parametrize("how", [P.TransformFromCopy, P.TransformMatchingShapes])
def test_morph_onto_vertex_keeps_authored_links(how, monkeypatch):
    f = diagram("down")
    b = f.vertices["B"].shift(P.RIGHT)
    other = b.copy().shift(P.UP)
    s = P.Scene(fps=10)
    s.add(f, other)
    s.timeline = how(other, b)
    unchanged(s, monkeypatch)


@pytest.mark.parametrize("fade", [P.FadeIn, P.FadeOut])
def test_ordinary_fade_is_placement(fade, run):
    f = diagram("chord")
    b = f.vertices["B"]
    ev = run(f, b.animate.shift(P.UP), fade(b, shift=P.RIGHT))
    for frame in (0, 5, 10, 13, 17, 19):
        attached(ev, f, frame)


def test_an_unrelated_follower_does_not_pin_the_link(run):
    f = DiGraph({"A": ["B"], "B": ["C"], "C": []}, layout=ROUND, key="f")
    f.vertices["C"].always.move_to(f.edges[AB])
    ev = run(f, f.vertices["B"].animate.shift(P.UP))
    for frame in (0, 3, 6, 10):
        attached(ev, f, frame)


@pytest.mark.parametrize("form", ["timeline", "returned", "next_to"])
def test_late_or_indirect_reads_cannot_silently_capture_an_authored_path(form):
    f = diagram("chord")
    s = P.Scene(fps=10)
    link, b = f.edges[AB], f.vertices["B"]
    s.add(f)
    if form == "timeline":
        s.timeline = P.Sequential(b.animate.set_color(P.RED), b.animate.shift(P.RIGHT))
    elif form == "returned":
        s.play(P.Indicate(b))
    else:
        b.shift(P.RIGHT)
    with pytest.raises(NotImplementedError, match=r"vertex 'B'.*live.get_center"):
        if form == "next_to":
            s.add(P.Dot().next_to(link))
        else:
            link.get_anchors()
        s.to_wire()


def test_early_plain_read_before_a_later_morph_remains_the_drawn_path(run):
    f = diagram("chord")
    link, b = f.edges[AB], f.vertices["B"]
    old = link.points
    b.shift(P.UP)
    ev = run(f, P.Transform(b, b.copy().shift(P.RIGHT)))
    np.testing.assert_allclose(ev.points(link.node.key, 0), old, atol=1e-6)


def test_vertex_paint_can_read_its_own_moving_link(run):
    f = diagram("chord")
    b, link = f.vertices["B"], f.edges[AB]
    b.node.opacity = .5 + .1*link.live.get_center()[1]
    ev = run(f, b.animate.shift(P.UP))
    for frame in (0, 3, 6, 10):
        attached(ev, f, frame)
