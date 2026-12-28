"""Figures, and light and paint on them, in a layer that keeps time of its own: they are as in one that doesn't, at another time."""

from __future__ import annotations

import gc
import os
import subprocess
from fractions import Fraction
from pathlib import Path

import pytest

import palladion as P
from palladion import expr as X
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import Limb

from .test_drawn import head as drawn_head
from .test_figure import girl
from .test_head import face
from .test_painted import leaning
from .test_turnaround import view

PLD_SCENE = Path(os.environ.get("PALLADION_PLD_SCENE") or Path(__file__).resolve().parents[4] / "build/release/bin/pld-scene")
pytestmark = pytest.mark.skipif(not PLD_SCENE.exists(), reason="no pld-scene built")
FPS, FRAMES = 10, 20


def bends(g):
    return lambda s: s.play(g["left elbow"].animate.set_angle(1.), run_time=.5)


def painted(s):
    """A picture, and a cuff of two colours, on an arm that bends."""
    g = girl()
    g.add(P.ImageMobject(leaning(), height=1.4).move_to((.9, 2.2, 0)), on="right arm")
    g.add(Limb(width=.3, color=[P.RED, P.BLUE]), on="left arm")
    return [g], lambda s: s.play(g["left elbow"].animate.set_angle(1.), g["right elbow"].animate.set_angle(1.), run_time=.5)


def lit(s):
    """By a lamp outside, and by one in its own hand."""
    window = P.Dot((3, 4, 0))
    s.add(window)
    g = girl()
    g.set_light(P.Lamp(window, front=1), P.Lamp(g["left hand"], front=1, reach=2))
    return [g], bends(g)


def by_a_candle(s):
    """That stands beside it in the layer, and goes to and fro."""
    candle, g = P.Dot((2, 3, 0)), girl()
    g.set_light(P.Lamp(candle, front=1, reach=2))
    candle.shift(P.RIGHT * X.sin(3 * X.time()))
    return [candle, g], bends(g)


def haired(s):
    """What hangs loose swings on by what carried it."""
    f = face()
    f.add(P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.3).move_to((.3, 1.7, 0)), over=1.3, loose=P.Spring(2.4, .3))
    return [f], lambda s: s.play(f.animate.shift(P.RIGHT), run_time=.5)


def turned(s):
    """A head of several sides goes round from one to the next after a point that a value outside moves, and its tuft is late on one
    spring in all of them."""
    x = P.ValueTracker(-3)
    tuft = lambda: P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.4).move_to((0, 1.5, 0))  # noqa: E731
    h = P.Head(*(view(a).add(tuft(), over=1.3, loose=P.Spring(2.4, .3)) for a in (0, .8, 1.57)), alive=1)
    h.look_at((x.value, 1, 0), head=.8)
    return [h], lambda s: s.play(x.animate.set_value(6), h.animate.set("happy"), run_time=.5)


def marked(s):
    """Drawings bent by a mark, whose outlines nothing has read before the film is written: it goes by a value outside that an act takes
    through numbers."""
    up, h = P.ValueTracker(0), drawn_head(along="turn")
    h["nose"].shift((.1, up.value, 0))
    g = P.Rig(joints={"hips": (0, -2), "neck": (0, -1), "top": (0, 1.2)}, chains={"body": "hips neck top"}).add(h, on="body")
    return [g], lambda s: s.play(P.Act(up, {.2: .3, .5: .1}), h.animate(run_time=.5).set(turn=1), g.animate(run_time=.5).set_pose({"neck": .4}))


def film(made, words: dict, nested: bool) -> P.Scene:
    s = P.Scene(fps=FPS)
    things, play = made(s)
    if nested:  # the delay said of a layer around the one that says the rest
        things = [P.Layer(*things, **{k: v for k, v in words.items() if k != "delay"})]
        words = {k: v for k, v in words.items() if k == "delay"}
    s.add(P.Layer(*things, **words))
    play(s)
    s.wait(FRAMES / FPS - .5)
    return s


def described(pld_ir, tmp, s: P.Scene, at=None) -> list[str]:  # noqa: F811
    """A digest of all that each frame draws, or of the one at frame `at`."""
    (tmp / "s.wire").write_bytes(s.to_wire() if at is None else s.to_wire(at=Fraction(at, FPS)))
    subprocess.run([pld_ir, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], check=True, capture_output=True)
    some = [] if at is None else ["--frames", f"{at}:{at + 1}"]
    out = subprocess.run([str(PLD_SCENE), "keys", str(tmp / "s.pldn"), "--steps", "1", *some], check=True, capture_output=True, text=True).stdout
    return [line.split()[1] for line in out.splitlines()]


@pytest.fixture
def uncollected():
    """No collection while the films are built. One that throws away an earlier test's scene in the midst of a build has a head
    that is half told asked for its places, and its irises come out up to a pixel off. The 55th mends the cause (4faff180e1) and
    takes this away."""
    gc.collect()
    gc.disable()
    yield
    gc.enable()


@pytest.mark.parametrize("made", [painted, lit, by_a_candle, haired, turned, marked])
@pytest.mark.parametrize("words, shown", [
    ({"delay": .2}, lambda k: k - 2), ({"speed": .5}, lambda k: k / 2), ({"frames_held": 2}, lambda k: k - k % 2),
    ({"speed": .5, "delay": .4, "frames_held": 2}, lambda k: (k - k % 2 - 4) / 2)], ids=["late", "slow", "on twos", "all three"])
def test_a_figure_is_drawn_as_at_the_time_its_layer_shows(pld_ir, tmp_path, made, words, shown, uncollected) -> None:  # noqa: F811
    plain = described(pld_ir, tmp_path, film(made, {}, False))
    assert "refused" not in plain and len(set(plain)) > 5
    for nested in (False, True):
        got = described(pld_ir, tmp_path, s := film(made, words, nested))
        assert [k for k in range(FRAMES) if (t := shown(k)) >= 0 and t == int(t) and got[k] != plain[int(t)]] == [], nested
    assert [k for k in (3, 8) if described(pld_ir, tmp_path, s, k) != [got[k]]] == []  # and one frame by itself is the whole film's
