"""A read on the line after animations of one object that overlapped: what the film leaves, wherever each started."""

from __future__ import annotations

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline.late_cues import LateCueWarning

FPS = 10


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


ACTS = {
    "shift": lambda a, b, r, kw: a.animate(**kw).shift(P.UP * r),
    "to": lambda a, b, r, kw: a.animate(**kw).move_to((r, -r, 0)),
    "turn": lambda a, b, r, kw: P.Rotate(a, r, **kw),
    "scale": lambda a, b, r, kw: a.animate(**kw).scale(1 + r / 4),
    "stretch": lambda a, b, r, kw: a.animate(**kw).stretch(1 + r / 2, 1),
    "stretch, turned": lambda a, b, r, kw: a.animate(**kw).rotate(r / 2).stretch(1 + r / 3, 0),
    "tilt": lambda a, b, r, kw: P.Rotate(a, r / 2, axis=P.RIGHT, **kw),
    "beside": lambda a, b, r, kw: b.animate(**kw).next_to(a, P.RIGHT),
    "beside it": lambda a, b, r, kw: a.animate(**kw).next_to(b, P.LEFT),
    "opacity": lambda a, b, r, kw: a.animate(**kw).set_opacity(r / 4),
    "colour": lambda a, b, r, kw: a.animate(**kw).set_color([P.RED, P.BLUE, P.GREEN][round(r)]),
    "stroke": lambda a, b, r, kw: a.animate(**kw).set_stroke(width=2 * r),
    "shine": lambda a, b, r, kw: a.animate(**kw).set_brightness(r / 4),
    "as wide": lambda a, b, r, kw: b.animate(**kw).match_width(a),
    "accent": lambda a, b, r, kw: P.Indicate(a, run_time=kw["run_time"]),
    "away": lambda a, b, r, kw: P.FadeOut(a, shift=P.UP, **kw),
    "back": lambda a, b, r, kw: P.FadeIn(a, **kw),
}
READS = {
    "a stands": lambda a, b: a.get_center()[:2],
    "a is wide": lambda a, b: [a.width],
    "b stands": lambda a, b: b.get_center()[:2],
    "a is painted": lambda a, b: [a.get_fill_opacity(), a.get_stroke_width()],
    "a is bright": lambda a, b: [a.get_brightness()],
    "a is coloured": lambda a, b: a.get_fill_color().to_rgb(),
    "b is wide": lambda a, b: [b.width],
}


def _filmed(film) -> dict:
    """What `READS` ask, in the last frame."""
    a, b = (film.points(k, -1)[:, :2] for k in "ab")
    paint = film.style("a", -1)
    middle = [(p.min(0) + p.max(0)) / 2 for p in (a, b)]
    return {"a stands": middle[0], "a is wide": [np.ptp(a[:, 0])], "b stands": middle[1],
            "a is painted": [film.prop("a", "fill_opacity", -1)[0], paint[-1]],
            "a is bright": film.prop("a", "brightness", -1), "a is coloured": paint[:3], "b is wide": [np.ptp(b[:, 0])]}


def _scene():
    s = P.Scene(fps=FPS)
    a = P.Rectangle(width=2, height=1, color=P.GREEN, fill_opacity=.8, key="a")
    b = P.Square(1, color=P.WHITE, fill_opacity=1, key="b").shift(P.LEFT * 3)
    s.add(a, b)
    return s, a, b


def _asked(*of) -> dict:
    out = {}
    for k, read in READS.items():
        try:
            out[k] = read(*of)
        except DiagnosticError as e:
            assert e.code == "PLAY_READ_UNKNOWN"
    return out


def _some(rng) -> list:
    """`(what, when, how long, how much, its rate)` of a few animations."""
    return [(rng.choice([*ACTS]), rng.randint(0, 9), rng.choice([3, 4.6, 5, 8, 12]), rng.randint(0, 2) + .5,
             rng.choice([P.linear, P.smooth])) for _ in range(rng.randint(2, 5))]


@pytest.mark.parametrize("held", ["typed", "spoken", "spoken, one waits", "typed, beside a replacement"])
@pytest.mark.parametrize("block", range(10))
def test_a_read_is_what_the_film_leaves_however_the_animations_before_it_overlap(block, held, pld_ir, tmp_path, says):
    answered = asked = 0
    for seed in range(block * 10, block * 10 + 10):
        rng = random.Random(seed + 500 * held.startswith("spoken"))
        acts = _some(rng)
        s, *of = _scene()
        items = [ACTS[what](*of, r, {"run_time": n / FPS, "rate_func": rate}) for what, _, n, r, rate in acts]
        if held.startswith("spoken"):
            words = sorted({at for _, at, *_ in acts})
            voice = says(s, [w / FPS for w in words], 3)
            play = [voice, *(x.at(voice.cue(f"w{words.index(at)}")) for x, (_, at, *_) in zip(items, acts, strict=True))]
            if held != "spoken":
                late = rng.randrange(len(acts))
                play[1 + late] = P.Sequential(P.Wait((acts[late][1] + rng.randint(1, 4)) / FPS), play[1 + late])
        else:
            play = [x.delay(at / FPS) for x, (_, at, *_) in zip(items, acts, strict=True)]
        if held == "typed, beside a replacement":  # of another object of their group, whose place in it is taken
            c, d = (P.Square(1, key=k).shift(3 * P.DOWN) for k in "cd")
            s.add(P.VGroup(*of, c))
            play.append(P.ReplacementTransform(c, d, run_time=.3))
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            s.play(*play)
            if rng.random() < .3:
                s.play(of[1].animate(run_time=.2).next_to(of[0], P.DOWN))
            got = _asked(*of)
            s.wait(.1)
            film = _filmed(Evaluated(pld_ir.exe, s, tmp_path, f"f{seed}"))
        for k, value in got.items():
            np.testing.assert_allclose(value, film[k], atol=1e-5, err_msg=f"{seed}: {k} after {acts}")
        answered, asked = answered + len(got), asked + len(READS)
    assert answered > .75 * asked


@pytest.mark.parametrize("closer", [False, True])
def test_a_read_goes_on_answering_as_the_words_come_closer(pld_ir, tmp_path, says, closer):
    s, a, *_ = _scene()
    voice = says(s, [.2, .6 if closer else 1.5], 3)
    s.play(voice, a.animate(run_time=1).shift(P.RIGHT).at(voice.cue("w0")), a.animate(run_time=1).shift(P.UP).set_opacity(.3).at(
        voice.cue("w1")))
    np.testing.assert_allclose(a.get_center(), (1, 1, 0), atol=1e-9)
    assert a.get_fill_opacity() == pytest.approx(.3)


@pytest.mark.parametrize("first, second, read", [(.01, 0, None), (0, .01, .6), (.2, 0, .3), (0, .2, .6)])
def test_two_paints_on_one_frame_are_read_as_the_film_takes_them(pld_ir, tmp_path, first, second, read):
    """The one written later, where neither has a frame of its own; the read of the first case is refused."""
    s, a, *_ = _scene()
    s.play(a.animate(run_time=first).set_fill(opacity=.3), a.animate(run_time=second).set_fill(opacity=.6))
    if read is None:
        with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
            a.get_fill_opacity()
    else:
        assert a.get_fill_opacity() == read
    s.wait(.1)
    assert Evaluated(pld_ir.exe, s, tmp_path).prop("a", "fill_opacity", -1)[0] == pytest.approx(read or .6)


@needs_daemon
@pytest.mark.usefixtures("measured")
@pytest.mark.parametrize("held", [P.VGroup, P.Flex])
def test_a_shift_in_a_group_that_an_edit_before_it_sized_is_as_long_as_said(pld_ir, tmp_path, held):
    """The turn overlaps both, so all three are taken as one; the shift starts in a group that is larger by then."""
    a, b = P.Square(1, key="a"), P.Square(1, key="b").shift(2 * P.RIGHT)
    s, g = P.Scene(fps=10), held(a, b)
    s.add(g)
    s.play(P.Sequential(g.animate(run_time=.2).scale(2), a.animate(run_time=.2).shift(P.UP)), a.animate(run_time=.3).rotate(.5))
    at = a.get_center()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    pts = ev.points("a", -1)
    np.testing.assert_allclose(at, (pts.min(0) + pts.max(0)) / 2, atol=1e-6)
    assert at[1] == pytest.approx(1)


def test_a_place_that_follows_a_value_is_compared_for_each_way_the_times_may_fall():
    """The group's move may start on either of two frames: the line of the play stopped on the comparison."""
    s, t = P.Scene(fps=24), P.ValueTracker(.25)
    a, b = P.Square(1, key="a").move_to((t.value, 0, 0)), P.Square(1, key="b").shift(P.RIGHT)
    g = P.VGroup(a, b)
    s.add(g, t)
    s.play(b.animate(run_time=.2).set_stroke(P.BLUE), P.Sequential(b.animate(run_time=.2).move_to((0, 1, 0)), g.animate(
        run_time=.37).next_to(b, P.UP)))
    s.wait(.1)
    s.to_wire()


def test_where_nothing_says_when_two_that_overlap_start_a_read_is_refused():
    s, a, *_ = _scene()
    s.play(P.Sequential(P.Wait((0, 1)), a.animate.shift(P.UP)), a.animate(run_time=1.5).next_to(P.ORIGIN, P.LEFT))
    with pytest.raises(DiagnosticError, match="both change one object, and nothing says that one is over"):
        a.get_center()


@pytest.mark.parametrize("read", [False, True])
def test_what_a_read_went_by_holds_where_one_waits(pld_ir, tmp_path, says, read):
    """One that waits takes along those whose distances to it a read went by, and no others."""
    s, a, b = _scene()
    voice = says(s, [.2, .5], 3)
    up = a.animate(run_time=1.2, rate_func=P.linear).shift(P.UP * 3).at(voice.cue("w0"))
    s.play(voice, P.Sequential(P.Wait(.4), up), b.animate(run_time=.3).align_to(a, P.DOWN).at(voice.cue("w1")))
    low = b.get_bottom()[1] if read else None
    s.wait(.1)
    with pytest.warns(LateCueWarning) as told:
        film = Evaluated(pld_ir.exe, s, tmp_path)
    assert len(told) == 1 + read
    began = next(f for f in range(12) if film.points("b", f + 1)[0, 1] != film.points("b", f)[0, 1])
    assert began == (7 if read else 5)
    if read:
        assert low == pytest.approx(film.points("b", -1)[:, 1].min(), abs=1e-6)


def test_a_length_a_read_went_by_stays(pld_ir, tmp_path):
    """The solve gives 0.46 s four frames or five."""
    s, a, b = _scene()
    s.play(P.Sequential(a.animate(run_time=.46, rate_func=P.linear).shift(P.UP), P.Wait(.1).at(.4)),
           b.animate(run_time=.3).align_to(a, P.DOWN).delay(.1))
    low = b.get_bottom()[1]
    s.wait(.1)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        film = Evaluated(pld_ir.exe, s, tmp_path)
    assert low == pytest.approx(film.points("b", -1)[:, 1].min(), abs=1e-6)
