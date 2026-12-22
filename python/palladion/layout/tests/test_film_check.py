"""The film checker (`film_check`) on small built films: each holds a planted defect beside the
good picture nearest to it, and exactly the defect is found."""

from __future__ import annotations

import os

import numpy as np
import pytest

import palladion as P
from palladion import runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.mobject import using_measure_provider

from .film_check import Film, crossings, flatten, gap, main, trimmed

SQUARE = flatten([0, 1, 1, 1, 4], [0, 0, 1, 0, 1, 1, 0, 1])


def test_the_distance_of_two_inks() -> None:
    assert gap(SQUARE, SQUARE + 1.05, .1) == pytest.approx(.05 * 2 ** .5)
    assert gap(SQUARE, SQUARE + 1.05, .01) is None
    assert gap(SQUARE, SQUARE + .5, .01) == 0
    assert gap(SQUARE, .5 * SQUARE + .25, .01) == 0  # one inside the other
    line = np.array([[.2, .5, .8, .5]])
    assert gap(SQUARE, line, 0, fill_b=False) == 0  # a line that ends inside the ink
    ring = np.vstack([SQUARE, .5 * SQUARE[:, [2, 3, 0, 1]] + .25])  # a hole, wound the other way
    assert gap(ring, .2 * SQUARE + .4, .01) is None  # and ink standing free in it


def test_a_trimmed_line_is_the_part_that_is_drawn() -> None:
    line = flatten([0, 1, 1], [0, 0, 1, 0, 1, 1])
    assert trimmed(line, .25, .75) == pytest.approx(np.array([[.5, 0, 1, 0], [1, 0, 1, .5]]))
    assert len(crossings(line, np.array([[.5, -1, .5, 1]]))) == 1


@pytest.fixture
def film(tmp_path, built):  # noqa: F811
    """Builds what `act(scene)` makes and reads the package back."""
    pld_ir, tool = built

    def make(act, **options) -> Film:
        with using_measure_provider(TypesetToolProvider(tool)):
            s = P.Scene(fps=20)
            s.timeline = act(s)
            assert runner.run(s, ["--build", "--out", str(tmp_path)], script=tmp_path / "film.py") == runner.EXIT_OK
        return Film.read(tmp_path / "film.pldn", pld_ir=pld_ir, jobs=2, **options)

    return make


def text(said: str, x: float = 0, y: float = 0, **options) -> P.Text:
    return P.Text(said, font_size=36, key=said, **options).move_to((x, y, 0))


def told(film: Film, **options) -> list[tuple]:
    return [(f.kind, f.strong, *f.names) for f in film.findings(**options)]


def test_two_texts_on_top_of_each_other_and_not_one_that_replaces_another(film) -> None:
    def act(s):
        a, b, late = text("alpha", -4, 2), text("beta", -4, 2), text("gamma", -4, 2)
        c, d = text("upper", 3, 2), text("lower", 3, 1.4)  # neighbours, close and clear
        e, f = text("under", 3, -2), text("over", 3.1, -2)
        s.add(a, c, d, e)
        return P.Sequential(P.Wait(1), P.Parallel(P.FadeOut(a), P.FadeIn(b)), P.Wait(1),
                            P.ReplacementTransform(b, late), P.Wait(1), P.FadeIn(f), P.Wait(1))

    made = film(act)
    assert told(made) == [("texts touch", True, 'under "under"', 'over "over"')]
    hit, = made.findings()
    assert 100 <= hit.first <= 115 and hit.last == made.frames[-1].index  # from late in the last fade
    assert told(made, excuse=["over & under"]) == told(made, excuse=["ov*"]) == []


def test_a_text_that_only_fades_in_over_another_before_that_one_leaves(film) -> None:
    def act(s):
        a, b = text("first", 0, 0), text("then", 0, 0)
        s.add(a)
        return P.Sequential(P.FadeIn(b), P.FadeOut(a))  # one after the other, not across

    made = film(act)
    assert told(made) == [("texts touch", True, 'first "first"', 'then "then"')], made.findings()


def test_labels_that_meet_while_they_move(film) -> None:
    def act(s):
        t = P.ValueTracker(0., key="t")
        a, b = text("left", -2, 0), text("right", 2, 0)
        b.shift(P.LEFT * 4 * t.value)
        s.add(t, a, b)
        return P.Sequential(t.animate(run_time=2, rate_func=P.linear).set_value(1.), P.Wait(1))

    made = film(act)
    assert told(made) == [("texts touch", True, 'left "left"', 'right "right"')]
    assert 20 <= made.findings()[0].first <= 39


def test_a_copy_that_leaves_its_original_and_lands_elsewhere(film) -> None:
    def act(s):
        a = text("origin", -3, 0)
        s.add(a)
        c = a.copy()
        s.add(c)
        return P.Sequential(P.Wait(1), c.animate(run_time=2).shift((5, 0, 0)), P.Wait(1))

    assert told(film(act)) == []


def test_a_text_past_the_edge_and_not_one_that_slides_in(film) -> None:
    def act(s):
        cut, sliding = text("too far right", 6.3, 1), text("sliding", -12, -1)
        s.add(cut, sliding)
        return P.Sequential(sliding.animate(run_time=2, rate_func=P.linear).move_to((0, -1, 0)), P.Wait(1))

    made = film(act)
    assert told(made) == [("text cut", True, 'too far right "too far right"')]
    assert "right edge" in made.findings()[0].detail


def test_a_moved_camera_cuts_what_was_there_weakly_and_what_comes_later_strongly(film) -> None:
    def act(s):
        s.add(text("old", 3.5, 0), text("middle", 0, 0))
        late = text("late", 3.5, 1)
        zoom = s.camera.frame.animate(run_time=1).set(width=7.2)
        return P.Sequential(zoom, P.Wait(1), P.FadeIn(late), P.Wait(1))

    assert told(film(act)) == [("text cut", True, 'late "late"'), ("text cut", False, 'old "old"')]


def test_a_label_left_half_faded_and_not_a_dim_colour(film) -> None:
    def act(s):
        a, b, c = text("stuck", -3, 0), text("dim", 0, 0, color="#444444"), text("whole", 3, 0)
        s.add(a, b, c)
        return P.Sequential(a.animate(run_time=.5).set_opacity(.4), P.Wait(1), P.FadeOut(c, run_time=3))

    made = film(act)
    assert told(made) == [("half faded", True, 'stuck "stuck"')]
    assert "0.40" in made.findings()[0].detail


def test_a_line_through_a_text_and_not_one_behind_a_panel(film) -> None:
    def act(s):
        s.add(P.Line((-5, 1, 0), (5, 1, 0), key="rule"), text("struck", 0, 1), text("clear", 0, -1),
              P.Line((-5, -2, 0), (5, -2, 0), key="hidden"),
              P.Rectangle(width=4, height=1, fill_color="#112233", fill_opacity=1, stroke_width=0).move_to((0, -2, 0)),
              text("on a card", 0, -2))
        return P.Sequential(P.Wait(1))

    assert told(film(act)) == [("line over text", False, 'struck "struck"', "rule")]


def test_a_leader_across_a_curve_is_reported_when_asked(film) -> None:
    def act(s):
        s.add(P.Line((-5, 0, 0), (5, 0, 0), key="curve"), P.Line((0, 0, 0), (1, 1, 0), key="leader_a"),
              P.Line((2, -1, 0), (3, 1, 0), key="leader_b"))  # a starts on the curve, b crosses it
        return P.Sequential(P.Wait(1))

    assert told(film(act, cross=[("leader*", "curve")])) == [("lines cross", True, "leader_b", "curve")]
    with pytest.raises(ValueError, match="no node"):
        film(act, cross=[("leder*", "curve")])


def test_marks_against_their_data_under_a_moving_camera(film) -> None:
    def act(s):
        t = P.ValueTracker(0., key="t")
        good = P.Dot((0, 0, 0), key="good").shift(P.RIGHT * t.value)
        off = P.Dot((0, 1.25, 0), key="off")
        s.add(t, good, off)
        return P.Sequential(P.Parallel(t.animate(run_time=1, rate_func=P.linear).set_value(2.),
                                       s.camera.frame.animate(run_time=1).set(width=7.)))

    made = film(act)
    miss = made.against_data({"good": lambda f: (2 * f / 20, 0), "off": lambda f: (0, 1)})
    assert miss["good"].distance < 1e-6
    assert miss["off"].distance == pytest.approx(.25)
    with pytest.raises(KeyError):
        made.against_data({"none": lambda f: (0, 0)})


def test_the_command_reads_every_kth_frame_and_fails_on_a_strong_finding(film, capsys, monkeypatch) -> None:
    def act(s):
        s.add(text("one", 0, 0), text("two", .1, 0))
        return P.Sequential(P.Wait(2))

    made = film(act)
    if not os.environ.get("PALLADION_PLD_IR"):
        pytest.skip("the command finds pld-ir by PALLADION_PLD_IR")
    assert main([made.path, "--every", "5", "--jobs", "1"]) == 1
    out = capsys.readouterr().out
    assert "8 frames looked at, 1 strong" in out and 'one "one"  and  two "two"' in out
    assert main([made.path, "--excuse", "two"]) == 0
