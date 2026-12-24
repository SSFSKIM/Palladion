"""Label columns in built films, evaluated frame by frame by the engine."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.layout.areas import Area
from palladion.layout.columns import apart, stacked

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
    rates = 1.3, 1.1, -.4, -1.6  # they start at one point, so the given order is kept, first on top
    for d, k in zip(dots, rates):
        d.move_to((0., k * t.value, 0.))
    area = Area(1., -1.5, 2.5, 1.7, "ends")
    column = P.LabelColumn(dict(zip(dots, labels)), within=area, key="c")
    scene = P.Scene(fps=20)
    scene.add(*dots, column)
    scene.play(t.animate(run_time=1.5).set_value(1.5))
    scene.play(dots[0].animate(run_time=.5).shift(.5 * P.UP), t.animate(run_time=1).set_value(.3))
    scene.wait(.2)
    f = film(scene)
    before = None
    for frame in range(f.length):
        levels = [f.middle(f"d{k}", frame)[1] for k in range(4)]
        places = [f.middle(f"l{k}", frame)[1] for k in range(4)]
        np.testing.assert_allclose(places, least_squares(levels[::-1], [.4] * 4, .12, area.y0, area.y1)[::-1], atol=1e-6)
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


def pair(*places, **kw):
    dots = marks(*(places or ((0, 0), (0, 1))))
    column = P.LabelColumn(dict(zip(dots, tags(len(dots)))), key="c", **kw)
    scene = P.Scene(fps=10)
    scene.add(*dots)
    return scene, dots, column


def heights(f, frame, n=2):
    return [f.middle(f"l{k}", frame)[1] for k in range(n)]


def in_their_marks_order(f, n, between=None, within=.3, fps=20):
    """At every frame but those about a change of order the labels stand at the best places in the marks' order,
    and nowhere does one jump. `between` are the ends of the area."""
    levels = np.array([[f.middle(f"d{k}", frame)[1] for k in range(n)] for frame in range(f.length)])
    places = np.array([[f.middle(f"l{k}", frame)[1] for k in range(n)] for frame in range(f.length)])
    orders = [tuple(np.argsort(row, kind="stable")) for row in np.round(levels, 5)]
    turns = [i for i in range(1, f.length) if orders[i] != orders[i - 1]]
    looked = 0
    for frame, order in enumerate(orders):
        if all(abs(frame - i + .5) > within * fps for i in turns):
            offsets, size = stacked([.4] * n, .12)  # `apart` is held to `least_squares`, which tries every way
            best = apart(levels[frame, order], offsets, *((between[0], between[1] - between[0] - size) if between else (0., np.inf)))
            np.testing.assert_allclose(places[frame, order], best, atol=1e-4, err_msg=f"frame {frame}")
            looked += 1
    return turns, looked, np.abs(np.diff(places, axis=0)).max(initial=0.)


def test_labels_change_places_with_their_marks(film):
    scene, (a, b), column = pair()
    scene.add(column)
    scene.play(a.animate(run_time=1).shift(2 * P.UP))
    scene.wait(.1)
    f = film(scene)
    turns, looked, step = in_their_marks_order(f, 2, fps=10)
    last = f.length - 1
    assert len(turns) == 1 and looked >= 5 and step <= .5
    assert heights(f, 0) == pytest.approx([0, 1]) and heights(f, last) == pytest.approx([2, 1])
    assert f.opacity("c.leader.0", last) == f.opacity("c.leader.1", last) == 0.


def moved_by(how, scene, dots):
    everything = P.VGroup(*dots)
    if how == "a value":
        t = P.ValueTracker(0.)
        for d, (start, rate) in zip(dots, ((0, 1), (.8, -.3), (1.6, .5), (2.4, -1.7), (3.2, .1))):
            d.move_to((0, start + rate * t.value, 0))
        return [t.animate(run_time=3).set_value(3.), t.animate(run_time=2).set_value(0.)]
    if how == "their own plays":
        return [dots[0].animate.shift(2.5 * P.UP), dots[4].animate.move_to((0, .5, 0)),
                P.AnimationGroup(dots[1].animate.shift(P.UP), dots[2].animate.shift(P.DOWN))]
    if how == "other objects":
        return [P.Swap(dots[0], dots[3]), P.CyclicReplace(*dots[1:4]), dots[2].animate.next_to(dots[4], P.UP, buff=.5)]
    if how == "their group":
        return [everything.animate.rotate(P.PI), P.Rotate(everything, P.PI, about_point=P.UP), everything.animate.scale(1.5)]
    if how == "one after another":
        return [P.LaggedStart(*[d.animate.shift(k * P.UP) for d, k in zip(dots, (4, 1, -1, 2, -3))], lag_ratio=.4)]
    assert how == "a path"
    return [P.MoveAlongPath(dots[1], P.Line(dots[1].get_center(), 4 * P.UP))]


@pytest.mark.parametrize("how", ["a value", "their own plays", "other objects", "their group", "one after another", "a path"])
def test_labels_stand_in_their_marks_order_however_those_are_moved(film, how):
    dots, scene = marks(*[(0, .8 * k) for k in range(5)]), P.Scene(fps=20)
    animations = moved_by(how, scene, dots)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(5))), key="c"))
    for animation in animations:
        scene.play(animation)
        scene.wait(.7)
    f = film(scene)
    turns, looked, step = in_their_marks_order(f, 5)
    assert turns and looked >= .2 * f.length and step <= .9


def test_many_marks_that_pass_each_other(film):
    """Ten lines from one side to the other, each pair of which meets, in an area."""
    dots, t = marks(*[(0, 0)] * 10), P.ValueTracker(-1.)
    slopes = [.17 * k * k - 1.3 * k for k in range(10)]
    for k, d in enumerate(dots):
        d.move_to((0, slopes[k] * .4 * t.value + .05 * k, 0))
    scene = P.Scene(fps=20)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(10))), within=Area(1., -4., 3., 4., "a"), key="c"))
    scene.wait(.5)
    scene.play(t.animate(run_time=4).set_value(1))
    scene.wait(.5)
    turns, looked, step = in_their_marks_order(film(scene), 10, (-4., 4.))
    assert len(turns) > 8 and looked >= 20 and step <= 1.6


def test_marks_that_jump_take_their_labels_at_once(film):
    dots, scene = marks((0, 0), (0, 1), (0, 2)), P.Scene(fps=10)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(3))), key="c"))
    scene.wait(.5)
    scene.play(dots[0].animate(run_time=0).shift(3 * P.UP))
    scene.wait(.5)
    f = film(scene)
    assert heights(f, 4, 3) == pytest.approx([0, 1, 2]) and heights(f, 5, 3) == pytest.approx([3, 1, 2])


@pytest.mark.parametrize("jump_first", [True, False])
def test_a_jump_beside_a_crossing_moves_no_label_ahead_of_it(film, jump_first):
    """The turn at the crossing would last past the jump: it ends, or begins, there."""
    still, passing = (0, 4), ((0, 2.95), (0, 3)) if jump_first else ((0, 2), (0, 2.9))
    dots, scene = marks(*passing, still), P.Scene(fps=20)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(3))), gap=0., within=Area(1., -4., 3., 6., "a"), key="c"))
    cross = dots[0].animate(run_time=.4 if jump_first else 1., rate_func=P.linear).shift(P.UP)
    jump = dots[2].animate(run_time=0).move_to((0, 1, 0) if jump_first else (0, 0, 0))
    scene.wait(.5)
    for animation in (jump, cross) if jump_first else (cross, jump):
        scene.play(animation)
    scene.wait(.5)
    f = film(scene)
    at = next(i for i in range(1, f.length) if f.middle("d2", i)[1] < 3.)
    for frame in range(f.length):  # no label is outside its marks' levels, by more than the pushing apart takes
        levels = [f.middle(f"d{k}", frame)[1] for k in range(3)]
        assert min(levels) - .41 < min(heights(f, frame, 3)) and max(heights(f, frame, 3)) < max(levels) + .41, frame
    assert all(heights(f, i, 3)[2] == pytest.approx(4., abs=1e-4) for i in range(at))
    assert heights(f, at, 3)[2] == pytest.approx(f.middle("d2", at)[1], abs=1e-4)


@pytest.mark.parametrize("last", [True, False])
def test_marks_that_follow_a_value_and_are_shifted_too(film, last):
    t, dots = P.ValueTracker(0.), marks((0, 0), (0, 2))
    dots[0].move_to((0, t.value, 0))
    dots[1].move_to((0, 2 - t.value, 0))
    scene = P.Scene(fps=20)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(2))), key="c"))
    plays = [t.animate.set_value(2.), P.VGroup(*dots).animate.shift(P.LEFT + .5 * P.UP)]
    for animation in plays if last else plays[::-1]:
        scene.play(animation)
        scene.wait(.4)
    f = film(scene)
    turns, looked, _ = in_their_marks_order(f, 2)
    assert turns and looked > 10 and heights(f, f.length - 1) == pytest.approx([2.5, .5])


def test_a_mark_made_of_several_things(film):
    """A dot in a ring, moved by where its box is."""
    marks_ = [P.VGroup(P.Dot(key=f"d{k}"), P.Circle(.15)).shift(k * P.UP) for k in range(3)]
    scene = P.Scene(fps=20)
    scene.add(*marks_, P.LabelColumn(dict(zip(marks_, tags(3))), key="c"))
    for animation in (marks_[0].animate.move_to((0, 3, 0)), P.Swap(marks_[1], marks_[2]), marks_[1].animate.next_to(marks_[0], P.UP)):
        scene.play(animation)
        scene.wait(.4)
    f = film(scene)
    turns, looked, _ = in_their_marks_order(f, 3)
    assert len(turns) >= 3 and looked > 15


def test_the_build_does_not_slow_down_with_the_square_of_the_moves():
    """Each move is worked out once, however many read where it left its object."""
    from palladion.layout import moving_points

    dots, scene, made = marks(*[(0, k) for k in range(4)]), P.Scene(fps=20), []
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(4)))))
    for i in range(12):
        scene.play(P.Swap(dots[i % 4], dots[(i + 1) % 4]))
    add = moving_points._Track._add
    with pytest.MonkeyPatch.context() as patch:
        patch.setattr(moving_points._Track, "_add", lambda self, clip: (made.append(id(clip)), add(self, clip))[1])
        scene.to_wire()
    assert made and len(made) == len(set(made))


def test_marks_at_one_level_have_the_order_they_part_in(film):
    dots, t = marks((0, 0), (0, 0), (0, 0)), P.ValueTracker(0.)
    for d, rate in zip(dots, (1, -1, 0)):
        d.move_to((0, rate * t.value, 0))
    scene = P.Scene(fps=10)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(3))), key="c"))
    scene.wait(.5)
    scene.play(t.animate(run_time=1).set_value(1))
    f = film(scene)
    assert heights(f, 2, 3) == pytest.approx([.52, -.52, 0]) and heights(f, f.length - 1, 3) == pytest.approx([1, -1, 0])


def test_a_mark_that_becomes_another_shape_keeps_the_first_order(film):
    dots, scene = marks((0, 0), (0, 1), (0, 2)), P.Scene(fps=10)
    scene.add(*dots, P.LabelColumn(dict(zip(dots, tags(3))), key="c"))
    scene.play(P.Transform(dots[1], P.Dot((0, 4, 0)), run_time=.5))
    scene.play(dots[0].animate(run_time=.5).shift(3 * P.UP))
    scene.wait(.1)
    f = film(scene)
    assert heights(f, f.length - 1, 3) == pytest.approx([2.48, 3, 3.52])  # for marks at 3, 4 and 2


def test_the_order_is_the_marks_when_the_labels_first_show(film):
    """The first mark passes the second before the column comes in, by a move or by a value
    it follows; it passes back later, and so do the labels."""
    for follows in (False, True):
        dots, t = marks((0, 0), (0, 1)), P.ValueTracker(0.)
        if follows:
            dots[0].move_to((0, 2 * t.value, 0))
        column = P.LabelColumn(dict(zip(dots, tags(2))), key="c")
        scene = P.Scene(fps=10)
        scene.add(*dots)
        if not follows:
            scene.play(dots[0].animate(run_time=.5).shift(2 * P.UP))
        else:
            scene.play(t.animate(run_time=.5).set_value(1.))
        scene.play(P.FadeIn(column, run_time=.3))
        if not follows:
            scene.play(dots[0].animate(run_time=.5).shift(2 * P.DOWN))
        else:
            scene.play(t.animate(run_time=.5).set_value(0.))
        scene.wait(.1)
        f = film(scene)
        assert heights(f, 7) == pytest.approx([2, 1]), follows
        assert max(f.opacity(f"c.leader.{k}", 7) for k in range(2)) == 0.
        assert heights(f, f.length - 1) == pytest.approx([0, 1]), follows


def test_text_marks_have_an_order_too(film):
    """Their boxes are the build's to measure, and the order is still theirs, not the given one."""
    dots = [P.Text("low", key="d0"), P.Text("high", key="d1").shift(2 * P.UP)]
    column = P.LabelColumn(dict(zip(dots, tags(2))), key="c")
    scene = P.Scene(fps=10)
    scene.add(*dots, column)
    scene.play(dots[0].animate(run_time=.5).shift(.4 * P.UP))
    scene.wait(.1)
    f = film(scene)
    for frame in range(f.length):
        assert heights(f, frame)[0] < 1 < heights(f, frame)[1]


def test_the_order_in_a_timeline_given_as_a_tree(film):
    """There is no line at which the marks can be read once they moved; the build knows their way."""
    dots = marks((0, 0), (0, 1), (0, 3))
    column = P.LabelColumn(dict(zip(dots, tags(3))), key="c")
    scene = P.Scene(fps=10)
    scene.add(*dots)
    scene.timeline = P.Sequential(dots[0].animate(run_time=.5).shift(2 * P.UP), P.FadeIn(column, run_time=.3), P.Wait(.1))
    f = film(scene)
    assert heights(f, f.length - 1, 3) == pytest.approx([2, 1, 3])
    dots = marks((0, 0), (0, 1), (0, 3))
    still = P.LabelColumn(dict(zip(dots, tags(3))), key="c")
    scene = P.Scene(fps=10)
    scene.add(*dots)
    scene.timeline = P.Sequential(P.Wait(.2), P.FadeIn(still, run_time=.3))
    f = film(scene)
    assert heights(f, f.length - 1, 3) == pytest.approx([0, 1, 3])


def test_a_label_comes_and_goes_as_the_author_says():
    """Marks that pass while no label shows, a label without its leader: none stops the build."""
    scene, (a, b), column = pair()
    scene.play(P.FadeIn(column))
    scene.play(P.FadeOut(column))
    scene.play(a.animate.shift(2 * P.UP))
    scene.play(a.animate.shift(2 * P.DOWN))
    scene.play(P.FadeIn(column[0].label))
    scene.play(a.animate.shift(.9 * P.UP))
    scene.wait(.1)
    scene.to_wire()


def test_a_column_that_is_moved_is_refused():
    scene, dots, column = pair()
    P.VGroup(*dots, column).shift(P.UP)
    scene.add(column)
    with pytest.raises(ValueError, match="moved after the column was made.*make the column last"):
        scene.to_wire()
    moves = [lambda dots, c: c[0].animate.shift(P.UP),
             lambda dots, c: P.VGroup(dots[0], c[0]).animate.shift(P.UP),
             lambda dots, c: P.VGroup(*dots, c).animate(lag_ratio=.5).shift(P.UP),
             lambda dots, c: P.VGroup(*dots, c).animate.shift(P.UP).scale(2),
             lambda dots, c: P.VGroup(*dots, c).animate.scale(2),
             lambda dots, c: P.VGroup(*dots, c[0]).animate.shift(P.UP),
             lambda dots, c: P.AnimationGroup(P.VGroup(*dots, c).animate.shift(P.UP), P.Wait(2))]
    for move in moves:
        scene, dots, column = pair()
        scene.add(column)
        scene.play(move(dots, column))
        with pytest.raises(ValueError, match=r"LabelColumn \(made at .*The labels follow their marks.*leave the column"):
            scene.to_wire()
    column = P.LabelColumn([((0, 0), tags(1)[0])], key="c")
    scene = P.Scene(fps=10)
    scene.add(column)
    scene.play(column.animate.shift(P.UP))
    with pytest.raises(ValueError, match="The labels follow their marks"):
        scene.to_wire()


@pytest.mark.parametrize("within", [None, Area(1, -.5, 3, 1.5, "ends")])
def test_the_plot_moves_with_its_labels_whatever_else_moves(film, within):
    """One shift of all the marks and the column, while one mark grows longer; the area goes
    with it. No label leaves its place beside its mark, or jumps after."""
    t, dots = P.ValueTracker(.1), marks((0, 0), (0, .1), (-1, 1))
    dots[0] = P.Line((-.1, 0, 0), (t.value, 0, 0), key="d0")
    column = P.LabelColumn(dict(zip(dots, tags(3))), within=within, key="c")
    scene = P.Scene(fps=20)
    scene.add(*dots, column)
    scene.play(P.VGroup(*dots, column).animate(run_time=1).shift((-1, 2, 0)),
               t.animate(run_time=1).set_value(1.))
    scene.play(dots[1].animate(run_time=1).shift(1.2 * P.UP))
    scene.play(P.VGroup(*dots, column).animate(run_time=.5).move_to((0, 0, 0)))
    scene.play(P.VGroup(*dots, column).animate(run_time=0).shift((.5, -1, 0)))
    scene.wait(.2)
    f = film(scene)
    before = None
    for frame in range(f.length):
        now = np.array([f.middle(f"l{k}", frame)[:2] for k in range(3)])
        levels = [f.middle(f"d{k}", frame)[1] for k in range(3)]
        offset = f.middle("d2", frame)[:2] - (-1, 1)
        low, high = (None, None) if within is None else (within.y0 + offset[1], within.y1 + offset[1])
        np.testing.assert_allclose(now[:, 1], least_squares(levels, [.4] * 3, .12, low, high), atol=2e-6)
        reach = max(f.box(f"d{k}", frame)[1][0] for k in range(3))
        want = reach + .5 if within is None else max(reach + .5, within.x0 + offset[0])
        assert f.box("l0", frame)[0][0] == pytest.approx(want, abs=1e-5)
        if before is not None:  # no label goes further than a mark did
            assert np.abs(now[:, 1] - before[0]).max() <= np.abs(np.subtract(levels, before[1])).max() + 1e-5
        before = now[:, 1], levels


@pytest.mark.parametrize("side, dim, sign", [(P.RIGHT, 0, 1), (P.LEFT, 0, -1), (P.UP, 1, 1), (P.DOWN, 1, -1)])
@pytest.mark.parametrize("mark", ["point", "dot"])
def test_a_number_keeps_the_edge_beside_its_mark_as_it_grows(film, side, dim, sign, mark):
    """Beside a point that never moves too, and its neighbour keeps clear of it."""
    t = P.ValueTracker(1.)
    n = P.DecimalNumber(t.value, value_range=(0, 9999), num_decimal_places=0, font_size=36)
    at = (0., 0.) if mark == "point" else marks((0, 0))[0]
    column = P.LabelColumn([(at, n), ((.3, .3), tags(1)[0])], side, key="c")
    lo, hi = P.Dot(key="lo"), P.Dot(key="hi")
    lo.move_to(n.live.get_corner(P.DL))
    hi.move_to(n.live.get_corner(P.UR))
    scene = P.Scene(fps=10)
    scene.add(*([] if mark == "point" else [at]), column, lo, hi)
    scene.play(t.animate(run_time=1).set_value(9999.))
    scene.wait(.1)
    f = film(scene)
    edges, widths = [], []
    for frame in range(f.length):
        a, b = (f.middle(k, frame)[:2] for k in ("lo", "hi"))
        edges.append((a if sign > 0 else b)[dim])
        widths.append((b - a)[0])
        other = f.box("l0", frame)
        apart = [max(other[0][d] - b[d], a[d] - other[1][d]) for d in (0, 1)]
        assert max(apart) >= .12 - 1e-6, frame
    np.testing.assert_allclose(edges, [edges[0]] * len(edges), atol=1e-6)
    assert sign * edges[0] >= .5 - 1e-6 and widths[-1] > 3 * widths[0]


def test_a_number_that_starts_to_change_after_the_column_was_made_is_refused():
    number, (dot,) = P.DecimalNumber(3, num_decimal_places=0), marks((0, 0))
    column = P.LabelColumn({dot: number}, key="c")
    scene = P.Scene(fps=10)
    scene.add(dot, column)
    scene.play(P.ChangeDecimalToValue(number, 900))
    with pytest.raises(ValueError, match=r"P.DecimalNumber\(tracker.value, value_range=\(low, high\)"):
        scene.to_wire()


def test_a_lane_a_still_mark_covers_is_refused_and_a_moving_one_pushes_the_labels_out(film):
    area = Area(1, -1, 2, 1, "ends")
    scene, dots, column = pair((1.2, 0), (0, .5), within=area)
    scene.add(column)
    with pytest.raises(ValueError, match=r"made at .*'ends' is 0.58 too narrow"):  # 1.2 + .08 + .5 + .8 - 2
        scene.to_wire()
    scene, dots, column = pair((0, 0), (0, .5), within=area)
    scene.add(column)
    scene.play(dots[0].animate(run_time=1).shift(1.2 * P.RIGHT))
    scene.wait(.1)
    f = film(scene)
    assert f.box("l0", 0)[0][0] == pytest.approx(1)
    assert f.box("l0", f.length - 1)[0][0] == pytest.approx(1.2 + .08 + .5)


def test_a_compile_leaves_the_column_as_it_was():
    scene, (a, _), column = pair()
    scene.play(a.animate(run_time=1).shift(2 * P.UP))
    scene.play(P.FadeIn(column))
    scene.play(P.VGroup(a, _, column).animate.shift(P.UP))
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


def test_a_copy_checks_its_own_rows():
    scene, dots, column = pair()
    twin = column.copy()
    scene.add(twin)
    scene.play(twin.animate.shift(2 * P.UP))
    with pytest.raises(ValueError, match="The labels follow their marks"):
        scene.to_wire()
    scene, dots, column = pair()
    twin = column.copy().shift(P.UP)
    scene.add(twin)
    with pytest.raises(ValueError, match="moved after the column was made"):
        scene.to_wire()
    assert twin[twin[1].label] is twin[1] is twin[dots[1]]


@pytest.mark.parametrize("through", ["tracker", "another"])
def test_labels_follow_the_outline_of_what_a_value_draws(film, through):
    ax = P.Axes(x_range=(0, 4), y_range=(-3, 3), x_length=4, y_length=6, tips=False)
    u, v = P.ValueTracker(-2.), P.ValueTracker(0.)
    top = u.value if through == "tracker" else v.value
    if through == "another":
        v.set_value(u.value)
    bar = ax.plot_bars({1: top})[1]
    still = P.Dot((3, 2, 0), key="d1")
    column = P.LabelColumn([(bar, P.Rectangle(width=.8, height=.4, key="l0")), (still, P.Rectangle(width=.8, height=.4, key="l1"))],
                           key="c")
    scene = P.Scene(fps=10)
    scene.add(ax, bar, still, column)
    scene.play(u.animate.set_value(1.))
    f = film(scene)
    for frame, level in ((0, -1.), (f.length - 1, .5)):
        assert f.middle("l0", frame)[1] == pytest.approx(level, abs=1e-6)


def test_labels_follow_a_number_that_grows(film):
    v = P.ValueTracker(1.)
    n = P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 10000)).move_to(P.ORIGIN)
    column = P.LabelColumn([(n, P.Rectangle(width=.8, height=.4, key="l0"))], key="c")
    s = P.Scene(fps=10)
    s.add(n, column, P.Dot(n.live.get_right(), key="edge"))
    s.play(v.animate.set_value(10000.))
    f = film(s)
    for frame in (0, f.length - 1):
        assert f.box("l0", frame)[0][0] - f.middle("edge", frame)[0] == pytest.approx(.5, abs=2e-3)
