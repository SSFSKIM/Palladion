"""What reads or acts on an object after a change of its shape finds it as it is then."""

import numpy as np
import pytest

import palladion as P
from palladion.animation import (Broadcast, Circumscribe, Flash, MoveAlongPath,
                                 ShowPassingFlashWithThinningStrokeWidth, SpringTo)
from palladion.animation.tests.golden import TOL, Evaluated
from palladion.animation.tests.test_shape_scripts import apart, drawn
from palladion.morph import Transform


def scene(*handles, timeline):
    s = P.Scene(fps=10)
    s.add(*handles)
    s.timeline = timeline
    return s


@pytest.mark.parametrize("moved", ["source", "target"])
def test_a_later_box_is_the_objects_not_the_targets(moved, pld_ir, tmp_path):
    x, target = P.Square(), P.Circle().shift(2 * P.UP)
    label = P.Dot(key="marker")
    shift = x if moved == "source" else target
    s = scene(x, label, target, timeline=P.Sequential(
        Transform(x, target), shift.animate.shift(P.RIGHT), label.animate.move_to(x)))
    ev = Evaluated(pld_ir, s, tmp_path)
    pts = ev.points("marker", 30)
    expected = 2 * P.UP + (P.RIGHT if moved == "source" else 0.)
    np.testing.assert_allclose((pts.min(0) + pts.max(0)) / 2, expected, atol=1e-6)


LATER = {
    "Broadcast": Broadcast, "Flash": Flash, "Circumscribe": Circumscribe, "Indicate": P.Indicate, "Wiggle": P.Wiggle,
    "ApplyWave": P.ApplyWave, "a thinning flash": ShowPassingFlashWithThinningStrokeWidth, "FadeOut": P.FadeOut,
    "Uncreate": P.Uncreate, "Write": P.Write, "Rotate": lambda m: P.Rotate(m, 1.), "SpinIn": P.SpinInFromNothing,
    "Homotopy": lambda m: P.Homotopy(lambda x, y, z, t: (x + t * y, y, z), m), "a size": lambda m: m.animate.scale(2),
    "a colour": lambda m: m.animate.set_color(P.RED), "a path": lambda m: MoveAlongPath(m, P.Line(P.LEFT, P.UP)),
    "a copy": lambda m: P.TransformFromCopy(m, P.Triangle()), "a fade": lambda m: P.FadeTransform(m, P.Triangle()),
    "a match": lambda m: P.TransformMatchingShapes(m, P.Triangle())}


@pytest.mark.parametrize("effect", LATER.values(), ids=LATER)
def test_a_later_play_of_the_source_is_that_of_the_target_that_took_its_place(effect, pld_ir, tmp_path):
    def film(cls):
        a, b = P.Square(), P.Circle().shift(2 * P.RIGHT)
        s = P.Scene(fps=10)
        s.add(a)
        s.play(cls(a, b))
        s.play(effect(b if cls is P.ReplacementTransform else a))
        s.wait(.1)
        return Evaluated(pld_ir, s, tmp_path, name=cls.__name__)

    got, want = film(Transform), film(P.ReplacementTransform)
    assert len(got.frames) == len(want.frames)
    assert max(max(apart(drawn(got, f), drawn(want, f))) for f in range(1, len(got.frames))) <= TOL


def test_a_method_of_its_class_moves_the_parts_it_has_after_a_transform(pld_ir, tmp_path):
    class Pair(P.VGroup):
        def part(self, by):
            self[0].shift(P.LEFT * by)
            return self

    x, b = Pair(P.Square(key="a"), P.Square(key="b")), Pair(P.Circle(), P.Circle(), P.Circle())
    s = P.Scene(fps=10)
    s.add(x)
    s.play(Transform(x, b))
    s.play(x.animate.part(1))
    s.wait(.1)
    film = Evaluated(pld_ir, s, tmp_path)
    was, now = ([film.points(k, f)[:, 0].mean() for k in "ab"] for f in (10, len(film.frames) - 1))
    assert now == pytest.approx([was[0] - 1, was[1]], abs=1e-6)


def test_a_spring_brings_the_changed_shape_to_its_target(pld_ir, tmp_path):
    a = P.Square(key="a")
    s = scene(a, timeline=P.Sequential(Transform(a, P.Circle().shift(2 * P.RIGHT)),
                                       SpringTo(a, P.UP, stiffness=80, damping=12, run_time=3), P.Wait(.1)))
    pts = Evaluated(pld_ir, s, tmp_path).points("a", 40)
    np.testing.assert_allclose((pts.min(0) + pts.max(0)) / 2, P.UP, atol=1e-6)


@pytest.mark.parametrize("flash_first", [True, False])
def test_what_begins_with_the_change_finds_the_object_as_it_was(flash_first, pld_ir, tmp_path):
    a = P.Circle(key="a")
    plays = Flash(a), Transform(a, P.Square().shift(4 * P.RIGHT))
    s = scene(a, timeline=P.Parallel(*plays if flash_first else reversed(plays)))
    rays = np.concatenate([p for p, look in drawn(Evaluated(pld_ir, s, tmp_path), 5)[1:]])
    assert len(rays) == 12 * 4 and abs(rays.mean()) < 1e-9


def test_a_move_along_a_changed_shape_is_refused_and_one_along_the_target_builds():
    def build(cls):
        a, b, dot = P.Circle(), P.Square(), P.Dot()
        scene(a, dot, timeline=P.Sequential(cls(P.VGroup(a), P.VGroup(b)),
                                            MoveAlongPath(dot, a if cls is Transform else b))).to_wire()

    with pytest.raises(NotImplementedError, match=r"walks its path's points as they were built.*`path\.copy\(\)`.*"
                                                  r"\(Transform at .*test_transform_reads"):
        build(Transform)
    build(P.ReplacementTransform)


def test_a_live_box_follows_the_object_through_its_changes(pld_ir, tmp_path):
    from palladion.rate import linear

    a, b = P.Square(), P.Square().shift(3 * P.UP)
    row = P.VGroup(a, P.Circle().shift(4 * P.RIGHT))
    label = P.Dot(key="label")
    label.always.next_to(a, P.UP, buff=.25)
    marker = P.Dot(key="marker").move_to(a.live.get_center())
    s = scene(row, label, marker, timeline=P.Sequential(
        a.animate(rate_func=linear).shift(P.RIGHT),
        Transform(a, b, rate_func=linear),
        row.animate(rate_func=linear).shift(2 * P.RIGHT),
        Transform(a, P.Square().shift(P.DOWN), rate_func=linear), P.Wait(.2)))
    assert s.to_wire() == s.to_wire()
    ev = Evaluated(pld_ir, s, tmp_path)

    def center(name, f):
        pts = ev.points(name, f)
        return (pts.min(0) + pts.max(0)) / 2

    for f in range(41):
        x = np.interp(f, [0, 10, 20, 30, 40], [0, 1, 0, 2, 0])
        y = np.interp(f, [0, 10, 20, 30, 40], [0, 0, 3, 3, -1])
        np.testing.assert_allclose(center("marker", f), [x, y, 0.], atol=1e-6)
        np.testing.assert_allclose(center("label", f), [x, y + 1.33, 0.], atol=1e-6)


def test_a_captured_box_used_before_the_transform_remains_legal():
    a, b, marker = P.Square(), P.Circle(), P.Dot()
    scene(a, marker, timeline=P.Sequential(marker.animate.next_to(a), Transform(a, b))).to_wire()


def test_an_animation_played_in_another_timeline_starts_from_what_that_one_left(pld_ir, tmp_path):
    a, b, c = P.Circle(), P.Triangle(key="b").shift(P.RIGHT), P.Square(key="c")
    replacement = P.ReplacementTransform(a, c, key="again")
    ordinary = P.Sequential(replacement)
    s = scene(a, timeline=ordinary)

    def export():  # generated nodes record the export site
        return s.to_wire()

    original = export()
    s.timeline = P.Sequential(Transform(a, b, key="first"), replacement)
    assert export() == export()
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(ev.points("c", ev.spans["again"][0]).mean(0), P.RIGHT, atol=.1)
    s.timeline = ordinary
    assert export() == original


def test_a_deliberate_hold_of_a_line_lets_go_to_where_the_object_is_then(pld_ir, tmp_path):
    from palladion.rate import linear

    a, b = P.Square().shift(2 * P.LEFT), P.Square().shift(2 * P.RIGHT)
    start = a.live.get_center()
    line = P.Line(start, start + P.UP, key="line")
    marker = P.Dot(key="marker").move_to(start)
    s = scene(a, line, marker, timeline=P.Sequential(
        P.Parallel(Transform(a, b, rate_func=linear),
                   P.FadeIn(line, suspend_mobject_updating=True, rate_func=linear)),
        P.Wait(.2)))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in (1, 5, 9, 10, 11):
        assert ev.points("line", f)[0, 0] == pytest.approx(-2 if f < 10 else 2)
        assert ev.points("marker", f)[:, 0].max() == pytest.approx(min(2., .4*f - 2) + .08)
