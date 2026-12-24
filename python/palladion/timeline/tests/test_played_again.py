"""An animation played a second time plays again."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated


def centers(pld_ir, s, key="x"):
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)

    def at(frame):
        p = ev.points(key, frame)
        return (p.min(0) + p.max(0))[:2] / 2

    return at


def test_a_step_played_three_times_is_three_steps(pld_ir) -> None:
    s = P.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    step = x.animate(run_time=.1).shift(P.RIGHT)
    for _ in range(3):
        s.play(step)
    s.play(step, run_time=.3)
    at = centers(pld_ir, s)
    np.testing.assert_allclose([at(k)[0] for k in (0, 1, 2, 3, 6)], [0, 1, 2, 3, 4], atol=1e-6)


def test_a_group_and_what_is_in_it_play_again(pld_ir) -> None:
    s = P.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    up, turn = x.animate(run_time=.1).shift(P.UP), P.Rotate(x, P.PI / 2, about_point=P.ORIGIN, run_time=.1)
    both = P.Sequential(up, turn)
    s.play(both)
    s.play(both)
    s.play(P.Sequential(up, P.Wait(.1)))
    s.wait(.1)
    at = centers(pld_ir, s)
    for frame, want in ((1, (0, 1)), (2, (-1, 0)), (3, (-1, 1)), (4, (-1, -1)), (5, (-1, 0))):
        np.testing.assert_allclose(at(frame), want, atol=1e-6)


def test_a_blink_is_written_once(pld_ir) -> None:
    s = P.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    out, back = P.FadeOut(x, run_time=.2), P.FadeIn(x, run_time=.2)
    for _ in range(3):
        s.play(out)
        s.play(back)
    s.wait(.1)
    s.to_wire()


def test_a_timeline_may_name_an_animation_twice(pld_ir) -> None:
    s = P.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    step = x.animate(run_time=.1).shift(P.RIGHT)
    s.timeline = P.Sequential(step, P.Parallel(P.Wait(.1), step), P.Wait(.1))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert [round(float(ev.points("x", k)[:, 0].mean()), 6) for k in range(3)] == [0, 1, 2]


def test_what_is_held_to_a_moment_plays_once_and_says_what_to_write(pld_ir) -> None:
    s = P.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    step = x.animate(run_time=.1).shift(P.RIGHT).at(.5)
    s.play(step)
    with pytest.raises(ValueError, match=r"has been played, and `.at\(...\)` holds it to one moment.*`again = first.copy\(\).at"):
        s.play(step)
    s.play(step.copy().at(1.))
    s.wait(.2)
    at = centers(pld_ir, s)
    np.testing.assert_allclose([at(k)[0] for k in (4, 6, 9, 11)], [0, 1, 1, 2], atol=1e-6)


def test_what_another_scene_played_is_put_into_a_timeline_as_it_is(pld_ir) -> None:
    """A film takes the timelines of its shots' scenes, moments and all, and may be put into another in turn."""
    shot, x = P.Scene(fps=10), P.Square(key="x")
    shot.play(P.FadeIn(x, run_time=.1))
    shot.play(x.animate(run_time=.1).shift(P.RIGHT))
    shot.play(x.animate(run_time=.1).shift(P.UP).at(.4))
    film = P.Scene(fps=10)
    film.timeline = P.Parallel(shot.timeline, P.Sequential(P.Wait(.6)))
    film.timeline = P.Parallel(film.timeline, P.Wait(.8))
    ev = Evaluated(pld_ir.exe, film, pld_ir.tmp)
    at = [np.round(ev.points("x", k)[:, :2].mean(0), 6).tolist() for k in (1, 2, 4, 5)]
    assert at == [[0, 0], [1, 0], [1, 0], [1, 1]]
