"""Label columns in built films, evaluated frame by frame by the engine."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.layout.areas import Area

from .test_columns import least_squares

pytestmark = pytest.mark.usefixtures("release")


@pytest.fixture
def film(tmp_path, pld_ir):  # noqa: F811
    return lambda scene: Film(_run(scene, tmp_path, pld_ir))


class Film:
    def __init__(self, evaluated):
        self.at, self.length = evaluated, len(evaluated.frames)

    def box(self, key, f):
        p = self.at.points(key, f)
        return p.min(axis=0), p.max(axis=0)

    def middle(self, key, f):
        return np.mean(self.box(key, f), axis=0)

    def opacity(self, key, f):
        node = self.at.node(key, f)
        return float.fromhex(node["opacity"]) if node["visible"] else 0.


def marks(*places):
    return [P.Dot((*p, 0.), key=f"d{i}") for i, p in enumerate(places)]


def tags(n, height=.4):
    return [P.Rectangle(width=.8, height=height, key=f"l{i}") for i in range(n)]


def attached(f, k, frame):
    """The leader starts beside its mark and ends beside its label."""
    start, end = f.at.points(f"c.leader.{k}", frame)[[0, -1]]
    np.testing.assert_allclose(start[:2], f.middle(f"d{k}", frame)[:2] + (.08 + .06, 0), atol=2e-3)
    left, _ = f.box(f"l{k}", frame)
    np.testing.assert_allclose(end[:2], (left[0] - .06, f.middle(f"l{k}", frame)[1]), atol=1e-6)


def test_the_places_are_the_best_ones_at_every_frame(film):
    """Marks spread from one point, past the area at both ends, and come back, driven by a
    tracker; one of them is moved by its own animation too."""
    t, dots, labels = P.ValueTracker(0.), marks(*[(0, 0)] * 4), tags(4)
    rates = -1.6, -.4, 1.1, 1.3
    for d, k in zip(dots, rates):
        d.move_to((0., k * t.value, 0.))
    area = Area(1., -1.5, 2.5, 1.7, "ends")
    column = P.LabelColumn(dict(zip(dots, labels)), within=area, key="c")
    scene = P.Scene(fps=20)
    scene.add(*dots, column)
    scene.play(t.animate(run_time=1.5).set_value(1.5))
    scene.play(dots[3].animate(run_time=.5).shift(.5 * P.UP), t.animate(run_time=1).set_value(.3))
    scene.wait(.2)
    f = film(scene)
    before = None
    for frame in range(f.length):
        levels = [f.middle(f"d{k}", frame)[1] for k in range(4)]
        places = [f.middle(f"l{k}", frame)[1] for k in range(4)]
        np.testing.assert_allclose(places, least_squares(levels, [.4] * 4, .12, area.y0, area.y1), atol=1e-6)
        assert f.box("l0", frame)[0][0] == pytest.approx(1.)
        for k in range(4):
            attached(f, k, frame)
            off = np.abs(np.subtract(places, levels)).max() / .4  # all leaders or none
            shown = f.opacity(f"c.leader.{k}", frame)
            assert shown == pytest.approx(0. if off <= .2 else 1. if off >= .5 else shown, abs=1e-6)
        if before is not None:  # no label moves further than the marks did
            moved = np.abs(np.subtract(levels, before[0])).max()
            assert np.abs(np.subtract(places, before[1])).max() <= moved + 1e-6, frame
        before = levels, places


def test_labels_arrive_one_at_a_time_and_hold_their_places(film):
    dots, labels = marks((0, 0), (0, .1)), tags(2)
    column = P.LabelColumn(dict(zip(dots, labels)), key="c")
    scene = P.Scene(fps=10)
    scene.add(*dots)
    scene.play(P.FadeIn(column[dots[1]], run_time=.5))
    scene.wait(.2)
    scene.play(P.FadeIn(column[dots[0]], shift=.3 * P.RIGHT, run_time=.5))
    scene.wait(.2)
    scene.play(P.FadeOut(column, run_time=.5))
    scene.wait(.2)
    f = film(scene)
    for k, on in ((1, 5), (0, 12)):
        assert f.opacity(f"l{k}", on - 5) == 0 < f.opacity(f"l{k}", on) and f.opacity(f"l{k}", f.length - 1) == 0
        for frame in range(f.length):  # the leader comes and goes with its label
            if f.opacity(f"l{k}", frame) in (0, 1):
                assert f.opacity(f"c.leader.{k}", frame) == pytest.approx(f.opacity(f"l{k}", frame))
        np.testing.assert_allclose([f.middle(f"l{k}", x) for x in range(on, 19)], [f.middle(f"l{k}", 18)] * (19 - on))
    assert f.middle("l1", 18)[1] - f.middle("l0", 18)[1] == pytest.approx(.52)


def test_a_mark_that_slides_in_does_not_push_the_other_labels(film):
    dots, labels = marks((0, 0), (0, 1)), tags(2)
    column = P.LabelColumn(dict(zip(dots, labels)), key="c")
    scene = P.Scene(fps=10)
    scene.play(P.FadeIn(dots[0], column[0], run_time=.5))
    scene.play(P.FadeIn(dots[1], column[1], shift=2 * P.UP, run_time=1))
    scene.play(P.Indicate(dots[1]))
    scene.play(P.FadeOut(dots[1], column[1], shift=2 * P.DOWN, run_time=1))
    scene.wait(.1)
    f = film(scene)
    for x in range(5, f.length):
        np.testing.assert_allclose(f.middle("l0", x)[:2], (.98, 0), atol=1e-6)


def test_the_plot_moves_alone_and_the_labels_follow(film):
    ax = P.Axes(x_range=(0, 2), y_range=(0, 2), x_length=3, y_length=3, tips=False)
    dots = [P.Dot(ax.c2p(2, y), key=f"d{i}") for i, y in enumerate((.9, 1.))]
    column = P.LabelColumn(dict(zip(dots, tags(2))), key="c")
    scene = P.Scene(fps=10)
    scene.add(ax, *dots, column)
    scene.play(P.VGroup(ax, *dots).animate.shift(P.UP + P.LEFT))
    scene.wait(.1)
    f = film(scene)
    for frame in range(f.length):
        for k in range(2):
            attached(f, k, frame)
        np.testing.assert_allclose(f.middle("l0", frame) - f.middle("d0", frame),
                                   f.middle("l0", 0) - f.middle("d0", 0), atol=1e-6)


def test_the_whole_group_moves_and_the_labels_still_follow_after(film):
    dots = marks((0, 0), (0, .1))
    column = P.LabelColumn(dict(zip(dots, tags(2))), key="c")
    scene = P.Scene(fps=10)
    scene.add(*dots, column)
    scene.play(P.VGroup(*dots, column).animate(run_time=1).shift(P.UP))
    scene.play(dots[1].animate(run_time=1).shift(P.UP))
    scene.wait(.1)
    f = film(scene)
    for frame in range(f.length):
        for k in range(2):
            attached(f, k, frame)
    assert f.middle("l1", 5)[1] - f.middle("l1", 0)[1] == pytest.approx(.5, abs=1e-3)
    assert f.middle("l1", f.length - 1)[1] == pytest.approx(2.1)


def test_marks_on_a_number_line(film):
    line = P.NumberLine(x_range=(0, 10), length=10)
    x = P.ValueTracker(6.)
    dots = [P.Dot(line.n2p(4), key="d0"), P.Dot(key="d1").move_to(line.n2p(x.value))]
    column = P.LabelColumn(dict(zip(dots, tags(2))), side=P.UP, gap=.2, key="c")
    scene = P.Scene(fps=10)
    scene.add(line, *dots, column)
    scene.play(x.animate(run_time=1).set_value(4.4))
    scene.wait(.1)
    f = film(scene)
    for k, want in enumerate((-1., 1.)):
        np.testing.assert_allclose(f.middle(f"l{k}", 0)[:2], (want, .08 + .5 + .2), atol=1e-6)
    np.testing.assert_allclose([f.middle(f"l{k}", f.length - 1)[0] for k in range(2)], [-1.3, -.3], atol=1e-6)


def test_a_live_number_in_a_group_keeps_its_edge(film):
    """On the left the labels end at one edge, and a number that grows grows away from it."""
    y = P.ValueTracker(9.)
    dots = marks((0, 0), (0, 0))
    dots[0].move_to((0, y.value / 10, 0))
    number = P.DecimalNumber(y.value, value_range=(0, 200), num_decimal_places=0, font_size=36)
    name = P.Text("wind", font_size=36)
    label = P.VGroup(name, number.next_to(name, P.LEFT))
    column = P.LabelColumn({dots[0]: label, dots[1]: tags(2)[1]}, side=P.LEFT, key="c")
    edge = P.Dot(key="edge").move_to((label.live.get_right()[0], label.live.get_center()[1], 0))
    scene = P.Scene(fps=10)
    scene.add(*dots, column, edge)
    scene.play(y.animate(run_time=1).set_value(20.))
    scene.wait(.1)
    f = film(scene)
    for frame in range(f.length):
        want = (-.08 - .5, f.middle("d0", frame)[1])
        np.testing.assert_allclose(f.middle("edge", frame)[:2], want, atol=1e-6)


def crossing(**kw):
    dots = marks((0, 0), (0, 1))
    column = P.LabelColumn(dict(zip(dots, [P.Text("wind"), P.Text("coal")])), key="c", **kw)
    scene = P.Scene(fps=10)
    scene.add(*dots)
    return scene, dots, column


def test_marks_that_change_places_stop_the_build():
    scene, (a, _), column = crossing()
    scene.add(column)
    scene.play(a.animate(run_time=1, rate_func=P.there_and_back).shift(2 * P.UP))
    with pytest.raises(ValueError, match=r"test_columns_built.py:\d+\): the marks of the label 'wind' and the label "
                                         r"'coal' have changed places by 0.\d+ s.*crossing=True"):
        scene.to_wire()


def test_crossed_leaders_can_be_allowed(film):
    scene, (a, _), column = crossing(crossing=True)
    scene.add(column)
    scene.play(a.animate(run_time=1).shift(2 * P.UP))
    scene.wait(.1)
    f = film(scene)
    assert f.opacity("c.leader.0", f.length - 1) == 1.


def test_only_the_time_a_label_shows_counts(film):
    """The marks change places before the column arrives, which then has their new order."""
    scene, (a, _), column = crossing()
    scene.play(a.animate(run_time=1).shift(2 * P.UP))
    scene.play(P.FadeIn(column, run_time=.5))
    scene.wait(.1)
    f = film(scene)
    assert max(f.opacity(f"c.leader.{k}", f.length - 1) for k in range(2)) == 0.


def test_a_label_without_its_leader_is_refused():
    scene, dots, column = crossing()
    scene.play(P.FadeIn(column[0].label))
    scene.wait(.1)
    scene.to_wire()  # its mark stays level with it, so it never has a leader
    scene, (a, b), column = crossing()
    scene.play(P.FadeIn(column[0].label))
    scene.play(a.animate.shift(.9 * P.UP))
    with pytest.raises(ValueError, match=r"'wind' is shown without its leader. Write FadeIn\(column\[mark\]\)"):
        scene.to_wire()
    scene, (a, b), column = crossing()
    scene.add(column)
    scene.play(a.animate.shift(.9 * P.UP), P.FadeOut(column[1].label))
    with pytest.raises(ValueError, match=r"'coal' is removed without its leader"):
        scene.to_wire()


def test_a_column_that_is_moved_is_refused():
    scene, dots, column = crossing()
    P.VGroup(*dots, column).shift(P.UP)
    scene.add(column)
    with pytest.raises(ValueError, match="moved after the column was made.*make the column last"):
        scene.to_wire()
    scene, dots, column = crossing(within=Area(1, -2, 4, 2))
    scene.add(column)
    scene.play(P.VGroup(*dots, column).animate.shift(P.UP))
    with pytest.raises(ValueError, match="The column stays in its area: animate the marks"):
        scene.to_wire()
    scene, dots, column = crossing()
    scene.add(column)
    scene.play(column[0].animate.shift(P.UP))
    with pytest.raises(ValueError, match="The labels follow their marks"):
        scene.to_wire()


def test_a_compile_leaves_the_column_as_it_was():
    scene, (a, _), column = crossing()
    scene.play(a.animate(run_time=1).shift(2 * P.UP))
    scene.play(P.FadeIn(column))
    assert scene.to_wire() == scene.to_wire()


def test_a_copy_goes_on_following_the_marks(film):
    dots = marks((0, 0), (0, .1))
    column = P.LabelColumn(dict(zip(dots, tags(2))), key="c")
    twin = column.copy()
    for k, row in enumerate(twin):
        row.label.node.key = f"t{k}"
    assert twin[dots[1]] is twin[1]
    scene = P.Scene(fps=10)
    scene.add(*dots, column, twin)
    scene.play(dots[1].animate(run_time=1).shift(P.UP))
    scene.wait(.1)
    f = film(scene)
    for frame in range(f.length):
        for k in range(2):
            np.testing.assert_allclose(f.middle(f"t{k}", frame), f.middle(f"l{k}", frame), atol=1e-9)
