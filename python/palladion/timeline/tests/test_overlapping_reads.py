"""A read on the line after animations of one object that overlapped: what the film leaves, wherever each started."""

from __future__ import annotations

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads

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
    "beside": lambda a, b, r, kw: b.animate(**kw).next_to(a, P.RIGHT),
    "beside it": lambda a, b, r, kw: a.animate(**kw).next_to(b, P.LEFT),
    "opacity": lambda a, b, r, kw: a.animate(**kw).set_opacity(r / 4),
    "colour": lambda a, b, r, kw: a.animate(**kw).set_color([P.RED, P.BLUE, P.GREEN][round(r)]),
    "stroke": lambda a, b, r, kw: a.animate(**kw).set_stroke(width=2 * r),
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
    "a is coloured": lambda a, b: a.get_fill_color().to_rgb(),
    "b is wide": lambda a, b: [b.width],
}


def _filmed(film) -> dict:
    """What `READS` ask, in the last frame."""
    a, b = (film.points(k, -1)[:, :2] for k in "ab")
    paint = film.style("a", -1)
    middle = [(p.min(0) + p.max(0)) / 2 for p in (a, b)]
    return {"a stands": middle[0], "a is wide": [np.ptp(a[:, 0])], "b stands": middle[1],
            "a is painted": [film.prop("a", "fill_opacity", -1)[0], paint[-1]], "a is coloured": paint[:3], "b is wide": [np.ptp(b[:, 0])]}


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
    return [(rng.choice([*ACTS]), rng.randint(0, 9), rng.choice([3, 5, 8, 12]), rng.randint(0, 2) + .5,
             rng.choice([P.linear, P.smooth])) for _ in range(rng.randint(2, 5))]


@pytest.mark.parametrize("spoken", [False, True], ids=["typed", "spoken"])
@pytest.mark.parametrize("block", range(10))
def test_a_read_is_what_the_film_leaves_however_the_animations_before_it_overlap(block, spoken, pld_ir, tmp_path, says):
    answered = asked = 0
    for seed in range(block * 10, block * 10 + 10):
        acts = _some(random.Random(seed + 500 * spoken))
        s, *of = _scene()
        items = [ACTS[what](*of, r, {"run_time": n / FPS, "rate_func": rate}) for what, _, n, r, rate in acts]
        if spoken:
            words = sorted({at for _, at, *_ in acts})
            voice = says(s, [w / FPS for w in words], 3)
            play = voice, *(x.at(voice.cue(f"w{words.index(at)}")) for x, (_, at, *_) in zip(items, acts, strict=True))
        else:
            play = [x.delay(at / FPS) for x, (_, at, *_) in zip(items, acts, strict=True)]
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            s.play(*play)
            got = _asked(*of)
            s.wait(.1)
            film = _filmed(Evaluated(pld_ir.exe, s, tmp_path, f"f{seed}"))
        for k, value in got.items():
            np.testing.assert_allclose(value, film[k], atol=1e-5, err_msg=f"{seed}: {k} after {acts}")
        answered, asked = answered + len(got), asked + len(READS)
    assert answered > .8 * asked


@pytest.mark.parametrize("closer", [False, True])
def test_a_read_goes_on_answering_as_the_words_come_closer(pld_ir, tmp_path, says, closer):
    s, a, *_ = _scene()
    voice = says(s, [.2, .6 if closer else 1.5], 3)
    s.play(voice, a.animate(run_time=1).shift(P.RIGHT).at(voice.cue("w0")), a.animate(run_time=1).shift(P.UP).set_opacity(.3).at(
        voice.cue("w1")))
    np.testing.assert_allclose(a.get_center(), (1, 1, 0), atol=1e-9)
    assert a.get_fill_opacity() == pytest.approx(.3)


def test_where_nothing_says_when_two_that_overlap_start_a_read_is_refused():
    s, a, *_ = _scene()
    s.play(P.Sequential(P.Wait((0, 1)), a.animate.shift(P.UP)), a.animate(run_time=1.5).next_to(P.ORIGIN, P.LEFT))
    with pytest.raises(DiagnosticError, match="both change one object, and nothing says that one is over"):
        a.get_center()
