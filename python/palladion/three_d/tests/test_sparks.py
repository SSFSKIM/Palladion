"""Sparks: a table of formulas, so what it says is worked out here for every row at a time and held against the motion that the
words ask for, stepped by hand."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests import golden
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core import Lines, Table
from palladion.expr import Op
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.ink import _Over
from palladion.theme.colors import srgb_to_linear
from palladion.three_d import spark_light
from palladion.three_d.spark_light import lots
from palladion.timeline import moments

G = 9.81


class Now(_Over):
    """The rows of a table at a time, or each at a time of its own."""

    def __init__(self, table, columns, t, rows):
        super().__init__([rows, rows], {})
        self.table, self.columns, self.t = table, columns, t

    def value(self, e, frame):
        if e.op == Op.Time:
            return self.t
        if e.op == Op.Random:
            return lots(e.index, *(np.asarray(self.value(a, frame), float) for a in e.args))
        if e.op == X.AT:
            return Now(self.table, self.columns, np.maximum(self.value(e.args[1], frame), 0.0), self.params[0]).value(e.args[0], frame)
        if e.op == Op.Column:
            assert e.owner.table is self.table
            return column(self, e.owner.column)[..., e.owner.component]
        return super().value(e, frame)


def column(now: Now, k: int) -> np.ndarray:
    c, got = now.columns[k], now.__dict__.setdefault("got", {})
    if k not in got:
        rows = now.params[0]
        got[k] = c.values[rows.astype(int)] if c.values is not None else np.stack(
            [np.broadcast_to(np.asarray(now.value(e, None), float), rows.shape) for e in c.formula], -1)
    return got[k]


def look(sparks, t, columns=None) -> dict:
    """What its table says of every row at the time `t`, or of each at one of its own, by the columns' names."""
    table = sparks.node.table
    now = Now(table, columns or table.columns, t, np.arange(table.rows, dtype=float))
    with np.errstate(all="ignore"):
        got = {c.name: column(now, k) for k, c in enumerate(now.columns)}
    age, turns, life, big = got["born"].T
    bit = got["bit"][:, 0] > 0 if "bit" in got else np.zeros(table.rows, bool)
    there = got["shown"][:, 0] > 0
    return {**got, "age": age, "turns": turns, "life": life, "big": big, "there": there & ~bit, "bits": there & bit, "every": ~bit}


def stepped(at, v, k, seconds, falls=1.0, n=4000) -> np.ndarray:
    """Where what is thrown so stands after so long, by small steps: slowed by the share `k` of its speed a second."""
    p, v, dt = np.array(at, float) * np.ones(3), np.array(v, float), np.asarray(seconds)[:, None] / n
    p = np.broadcast_to(p, v.shape).copy()
    pull = np.array([0.0, 0.0, -G * falls])
    for _ in range(n):
        half = v + (pull - k[:, None] * v) * dt / 2
        p, v = p + half * dt, v + (pull - k[:, None] * half) * dt
    return p


# -- the way of one ------------------------------------------------------------------------------------------------------------
def test_each_flies_as_a_thing_that_falls_and_that_the_air_slows():
    got = look(P.Sparks((1, 2, 3), P.RIGHT, falls=.5, rate=200), 4.0)
    there = got["there"]
    assert there.sum() > 20
    v, k = got["thrown"][there, :3], got["thrown"][there, 3]
    assert np.allclose(got["place"][there], stepped((1, 2, 3), v, k, got["age"][there], falls=.5), atol=1e-4)


@pytest.mark.parametrize("air", [0, 1e-12, 1e-8, 1e-3, .1, 1, 30])
def test_with_little_air_or_none_it_is_the_parabola_and_with_no_weight_the_straight_line(air):
    for falls in (0, 1):
        got = look(P.Sparks((0, 0, 0), P.RIGHT, falls=falls, air=air, rate=100, lasts=(3, 5), bursts=0), 20.0)
        there = got["there"]
        t, v, k = got["age"][there], got["thrown"][there, :3], got["thrown"][there, 3]
        assert t.max() > 4 and k.max() == pytest.approx(air * 5, rel=.2, abs=1e-15)
        way, fallen = (t, t * t / 2) if air < 1e-5 else (-np.expm1(-k * t) / k, (t + np.expm1(-k * t) / k) / k)
        assert np.allclose(got["place"][there], v * way[:, None] - G * falls * fallen[:, None] * (0, 0, 1), rtol=1e-6, atol=1e-6)


def test_without_air_it_lands_when_the_parabola_does():
    got = look(P.Sparks((0, 0, 2), P.RIGHT, spread=60 * P.DEGREES, floor=0, air=0, rate=300, bursts=0), 5.0)
    up = got["thrown"][:, 2]
    assert np.allclose(got["first bounce"][:, 0], (up + np.sqrt(up * up + 4 * G)) / G, rtol=1e-9)


def test_what_nothing_pulls_down_lands_only_if_it_is_thrown_down():
    def level(**words):
        return look(P.Sparks(P.ORIGIN, P.RIGHT, spread=0, falls=0, rate=200, bursts=0, **words), 5.0)

    for air in (0, 1):
        assert np.array_equal(level(floor=0, air=air)["place"], level(air=air)["place"]), "along the floor"
    got = look(P.Sparks((0, 0, 1), P.RIGHT, spread=60 * P.DEGREES, falls=0, floor=0, rate=600, lasts=(1, 2), bursts=0), 5.0)
    down, k, lands = -got["thrown"][:, 2], got["thrown"][:, 3], got["first bounce"][:, 0]
    far = down > k  # it would get further down than 1 m before the air has stopped it
    assert .1 < far.mean() < .9 and (lands[~far] == 1e3).all() and np.allclose(down * -np.expm1(-k * lands) / k, np.where(far, 1, down / k), rtol=1e-6)
    assert (got["second bounce"][:, 0] == 1e3).all()


def test_most_of_them_stay_within_the_spread_and_to_all_sides_is_even():
    v = look(P.Sparks(direction=(1, 1, 0), spread=20 * P.DEGREES, rate=3000, bursts=0), 0.0)["thrown"][:, :3]
    aside = np.degrees(np.arccos(v @ (1, 1, 0) / np.linalg.norm(v, axis=1) / math.sqrt(2)))
    assert .92 < (aside < 20).mean() < .98 and np.median(aside) < 12 and aside.max() < 45
    v = look(P.Sparks(spread=P.PI, rate=3000, bursts=0), 0.0)["thrown"][:, :3]
    v /= np.linalg.norm(v, axis=1)[:, None]
    assert np.abs(v.mean(0)).max() < .04 and np.allclose((v * v).mean(0), 1 / 3, atol=.02)
    assert np.allclose(look(P.Sparks(direction=P.LEFT, spread=0), 0.0)["thrown"][:, 1:3], 0, atol=1e-12)


def test_many_are_small_and_soon_out_and_few_are_large_and_go_far():
    got = look(P.Sparks(rate=3000, speed=(2, 9), lasts=(.1, 1.2), size=(.001, .004), bursts=0), 0.0)
    v, k, width = np.linalg.norm(got["thrown"][:, :3], axis=1), got["thrown"][:, 3], got["width"][:, 0]
    assert 2 <= v.min() < v.max() <= 9 and .1 <= got["life"].min() and got["life"].max() <= 1.2 and .0006 < width.min() and width.max() <= .004
    far = v * (1 - np.exp(-k * got["life"])) / k
    assert np.median(got["life"]) < .35 and np.median(far) < 1.5 and far.max() > 4 and (far > 3).mean() < .1
    assert np.corrcoef(got["big"], far)[0, 1] > .8


def test_they_bounce_on_the_floor_with_less_speed_and_never_go_through_it():
    s = P.Sparks((0, 0, 1), P.RIGHT, floor=.2, rate=600, lasts=(.8, 1.4), bursts=0)
    one = look(s, 3.0)
    there = one["there"] & (one["first bounce"][:, 0] < one["life"] - .05)
    assert there.sum() > 100
    born, hits, e = 3.0 - one["age"], one["first bounce"][:, 0], 1e-4

    def at(age) -> np.ndarray:
        return look(s, born + age)["place"]

    assert np.allclose(at(hits)[there, 2], .2, atol=1e-3)
    before, after = (at(hits - e) - at(hits - 2 * e)) / e, (at(hits + 2 * e) - at(hits + e)) / e
    had, has = ((v[there] ** 2).sum(1) for v in (before, after))
    assert (before[there, 2] < 0).all() and (after[there, 2] > 0).all()
    assert (has < .85 * had).all() and .1 < np.median(has / had) < .5, "it loses more than half of its energy, as a rule"
    turned = np.degrees(np.arctan2(after[there, 1], after[there, 0]) - np.arctan2(before[there, 1], before[there, 0]))
    assert np.percentile(np.abs(turned), 80) > 5, "and scatters"
    for age in np.linspace(0, 1.4, 15):
        assert at(np.minimum(age, one["life"]))[:, 2].min() >= .2 - 1e-9
    again = one["second bounce"][:, 0]
    assert np.allclose(at(hits + again)[there & (again < 5), 2], .2, atol=2e-3)


def test_some_burst_into_a_star_of_small_ones_where_they_end():
    s = P.Sparks((0, 0, 1), P.RIGHT, rate=1000, bursts=.3, floor=.9)
    table = {c.name: c.values for c in s.node.table.columns}
    every = table["bit"][:, 0] == 0
    ends_so = table["bursts"][every, 0] > 0
    assert .25 < ends_so.mean() < .35 and (~every).sum() == 5 * ends_so.sum()
    got = look(s, 2.0)
    bits, since = got["bits"], got["age"] - got["life"]
    assert bits.sum() > 30 and since[bits].min() >= 0 and since[bits].max() < .1 and got["place"][:, 2].min() >= .9
    first = look(s, 2.0 - since - 1e-6)  # each just before its spark went out
    parent = got["spark"][:, 0].astype(int)
    assert np.allclose(first["place"][parent][bits], look(s, 2.0 - since + 1e-6)["place"][bits], atol=1e-4), "they begin where it ended"
    away = np.linalg.norm(got["place"] - first["place"][parent], axis=1)[bits]
    assert .02 < np.percentile(away, 90) < 1
    assert (got["light"][bits].max(1) > 0).all() and not look(P.Sparks(bursts=0), 1.0)["bits"].any()


def test_a_floor_is_a_height_or_the_top_of_a_thing():
    bench = P.Box(2, 1, .5).move_to((0, 0, .5))
    assert P.Sparks((0, 0, 1), floor=bench)._floor == pytest.approx(.75)
    on_it = look(P.Sparks((0, 0, 0), spread=30 * P.DEGREES, floor=0, rate=500), 2.0)
    assert (on_it["first bounce"][:, 0] > .1).all(), "one struck out of the floor itself flies off"


def test_they_are_light_that_goes_from_pale_to_deep_and_out():
    s = P.Sparks(color="#ffa040", rate=2000, bursts=0)
    got = look(s, 1.0)
    x, light = (got["age"] / got["life"])[got["there"]], got["light"][got["there"]]
    order = np.argsort(x)
    x, light = x[order], light[order]
    assert (np.diff(light[:, 0]) <= 1e-9).all() and light[0, 0] > 50 * light[-1, 0]
    red = light / light[:, :1]
    assert red[0, 1] > .6 and red[0, 2] > .3 and red[-1, 1] < .25 and red[-1, 2] < .02
    n = s.node
    assert isinstance(n, Lines) and n.dots and not n.covers and n.width_in == fb.LineWidth.Space and n.most_smear == 0 and not n.casts_shadows
    s.set_color("#4080ff")
    blue = look(s, 1.0)["light"][got["there"]][order]
    assert np.argmax(blue[-1]) == 2 and blue[0].min() > .3 * blue[0].max()


# -- how many, and when ----------------------------------------------------------------------------------------------------------
def test_so_many_are_born_a_second_and_a_row_is_used_again():
    s = P.Sparks(rate=300, lasts=(.1, .6), bursts=0)
    assert s.node.table.rows == math.ceil(300 * .7) + 1
    born, step = {}, .02
    out = {}
    for t in np.arange(0, 4, step):
        got = look(s, t)
        there, turns = got["there"], got["turns"]
        for row in np.flatnonzero(there):
            born.setdefault((row, turns[row]), t - got["age"][row])
            before = out.get(row)
            if before is not None and before[0] != turns[row]:
                assert t - got["age"][row] - before[1] >= .1 - 1e-6, "the row was empty for longer than a shutter is open"
            out[row] = turns[row], t - got["age"][row] + got["life"][row]
    begun = np.array(list(born.values()))
    assert ((begun >= 1) & (begun < 3)).sum() == pytest.approx(600, abs=6)
    row = next(r for r, k in born if (r, k + 1) in born)
    a, b = (look(s, t) for t in (1.0, 1.0 + s.node.table.rows / 300))
    assert np.allclose(a["age"], b["age"]) and np.allclose(b["turns"] - a["turns"], 1)
    assert not np.allclose(a["thrown"][row], b["thrown"][row]), "another one"


def test_the_same_seed_throws_the_same_sparks():
    a, b, c = (look(P.Sparks(seed=k, bursts=0), 2.5) for k in (4, 4, 5))
    assert np.array_equal(a["place"], b["place"]) and np.array_equal(a["light"], b["light"]) and not np.allclose(a["place"], c["place"])


def test_when_they_begin_and_end():
    s = P.Sparks(rate=400, begins=1, ends=1.5, lasts=(.1, .8))
    assert [look(s, t)["there"].any() for t in (.5, .99, 1.02, 1.5, 1.7, 2.4)] == [False, False, True, True, True, False]
    got = look(s, 1.7)
    assert ((1.7 - got["age"])[got["there"]] < 1.5).all()
    assert look(P.Sparks(), 0.0)["there"].any(), "it goes on already as the scene begins"
    assert not look(P.Sparks(begins=0), 0.0)["there"].any()


def test_a_blow_throws_so_many_at_once():
    s = P.Sparks(count=120, begins=1, lasts=(.3, .6), bursts=0)
    assert s.node.table.rows == 120
    assert [int(look(s, t)["there"].sum()) for t in (.99, 1.02, 1.25, 1.7)] == [0, 120, 120, 0]
    age = look(s, 1.1)["age"]
    assert .08 - 1e-9 <= age.min() and age.max() <= .1 + 1e-9
    slower = look(P.Sparks(count=100, begins=1, ends=1.5), 1.5)["age"]
    assert slower.max() > .49 and slower.min() < .01


@pytest.mark.parametrize("words", [dict(count=20), dict(rate=100)], ids=str)
def test_the_last_before_the_first_is_refused_where_it_shows_nothing(words):
    with pytest.raises(DiagnosticError, match=r"last is born at 1 s and the first at 2 s.*after the first"):
        P.Sparks(begins=2, ends=1, **words)

    def film(first=0, **more) -> P.Scene:
        s, ball = P.Scene(fps=10), P.Sphere()
        s.add(ball)
        s.wait(1)
        go = ball.animate(run_time=1).shift(P.UP)
        sparks = P.Sparks(**words, **{k: getattr(go, v) if isinstance(v, str) else v for k, v in more.items()})
        if first:
            s.wait(first)
        s.add(sparks)
        s.play(go)
        return s

    for more in (dict(begins="end", ends="start"), dict(begins="end", ends=1.5), dict(begins=2.5, ends="end")):
        with pytest.raises(DiagnosticError, match=r"last is born at \S+ s and the first at \S+ s, so there are none"):
            film(**more).to_wire()
    with pytest.raises(DiagnosticError, match=r"last is born at 1.5 s and the first when they come on the scene, at 3 s.*say with begins="):
        film(first=2, ends=1.5).to_wire()
    for more in (dict(begins="start", ends="end"), dict(ends="end"), dict(ends=1.5), dict(begins="start")):
        film(**more).to_wire()


def test_a_blow_that_comes_on_keeps_the_end_that_is_said(pld_ir, tmp_path):  # noqa: F811
    s, blow = P.Scene(fps=10), P.Sparks(count=20, ends=1.7)
    s.wait(1)
    s.add(blow)
    s.wait(1)
    got = golden.Evaluated(pld_ir, s, tmp_path).node(blow._gate, 15)["properties"]["value"]
    assert [float.fromhex(v) for v in got] == pytest.approx([.5, -.2])


def test_a_blow_may_be_one_instant_and_a_rate_takes_time():
    assert look(P.Sparks(count=30, begins=1, ends=1, bursts=0), 1.01)["there"].sum() == 30
    s, go = P.Scene(fps=10), P.Wait(1)
    s.add(P.Sparks(count=30, begins=go.end, ends=go.end))
    s.play(go)
    s.to_wire()
    with pytest.raises(DiagnosticError, match="so there are none"):
        P.Sparks(begins=1, ends=1)


def test_a_rate_that_follows_a_value():
    s = P.Sparks(rate=X.where(X.time() < 2, 600.0, 60.0), most=600, lasts=(.2, .4))
    many, few = look(s, 1.9)["there"].sum(), look(s, 3.0)["there"].sum()
    assert .05 < few / many < .2
    got = look(s, 2.1)
    born = (2.1 - got["age"])[got["there"]]
    assert (born < 2).sum() > 3 * (born >= 2).sum(), "those in the air fly on"


def test_a_spark_keeps_the_place_and_the_way_it_was_born_with():
    t = X.time()
    s = P.Sparks((3 * t, 0, 1), (X.cos(t), X.sin(t), 0), spread=0, falls=0, rate=300)
    got = look(s, 2.0)
    there, born = got["there"], 2.0 - got["age"]
    v, k = got["thrown"][there, :3], got["thrown"][there, 3]
    own = v - (3, 0, 0)  # beside what it takes along
    way = own / np.linalg.norm(own, axis=1)[:, None]
    assert np.allclose(way[:, 0], np.cos(born[there]), atol=1e-6) and np.allclose(way[:, 1], np.sin(born[there]), atol=1e-6)
    gone = (1 - np.exp(-k * got["age"][there])) / k
    assert np.allclose(got["place"][there], np.c_[3 * born[there], 0 * born[there], 1 + 0 * born[there]] + v * gone[:, None], atol=1e-6)


def test_a_spark_takes_along_the_speed_that_its_place_had():
    t, still = X.time(), P.Sparks((1, 0, 1), P.OUT, rate=400)
    swung = P.Sparks((.5 * X.cos(4 * t), 0, 1 + .5 * X.sin(4 * t)), P.OUT, rate=400)
    a, b = look(still, 3.0), look(swung, 3.0)
    born = 3.0 - b["age"]
    also = np.c_[-2 * np.sin(4 * born), 0 * born, 2 * np.cos(4 * born)]
    assert np.allclose(b["thrown"][:, :3] - a["thrown"][:, :3], also, atol=.05) and np.array_equal(a["born"], b["born"])
    assert not any(X.holds(e, *X.MOMENTS) for c in still.node.table.columns for e in c.formula or ())


def test_a_place_that_jumps_throws_nothing_and_one_that_stops_no_longer():
    t = X.time()
    jumps = look(P.Sparks((X.where(t < 2, 0.0, 5.0), 0, 0), P.OUT, rate=3000), 2.05)
    still = look(P.Sparks((0, 0, 0), P.OUT, rate=3000), 2.05)
    assert np.allclose(jumps["thrown"], still["thrown"], atol=1e-9)
    stops = look(P.Sparks((3 * X.minimum(t, 2), 0, 0), P.OUT, rate=3000), 2.4)
    also, born = (stops["thrown"] - look(P.Sparks(rate=3000), 2.4)["thrown"])[:, 0], 2.4 - stops["age"]
    assert np.allclose(also[born < 1.98], 3, atol=1e-6) and np.allclose(also[born > 2], 0, atol=1e-6)


# -- how much light there is -------------------------------------------------------------------------------------------------------
def test_lots_are_the_engines():
    of = np.random.default_rng(3).integers(0, 1 << 20, (3, 200))
    for seed in (0, 1, 12345, (1 << 32) - 1):
        assert [X._random(seed, v) for v in of.T] == lots(seed, *of).tolist()


def burns(sparks, times) -> np.ndarray:
    """What all rows of the table give at each time, by what the engine draws them as."""
    out = []
    for t in times:
        got = look(sparks, t)
        out.append(((got["light"] @ (.2126, .7152, .0722)) * got["width"][:, 0] ** 2 * (got["shown"][:, 0] > 0)).sum())
    return np.array(out)


def flickers(pld_ir, tmp_path, scene, sparks, frames) -> np.ndarray:  # noqa: F811
    film = golden.Evaluated(pld_ir, scene, tmp_path)
    return np.array([float.fromhex(film.node(sparks._burning, k)["properties"]["value"][0]) for k in frames])


@pytest.mark.parametrize("words", [dict(rate=300), dict(rate=200, begins=.5, ends=1.2), dict(rate=150, bursts=1, floor=0), dict(count=60, begins=.6)], ids=str)
def test_flicker_is_the_light_of_all_that_burn(words, pld_ir, tmp_path):  # noqa: F811
    s, sparks = P.Scene(fps=10), P.Sparks(lasts=(.1, .6), **words)
    lamp = P.Lamp((0, 0, 2), size=(1, 1), aim=P.ORIGIN, strength=2 * sparks.flicker)
    s.add(sparks, lamp)
    s.wait(2)
    frames = [3, 6, 7, 8, 9, 11, 14, 19]
    got = flickers(pld_ir, tmp_path, s, sparks, frames)
    # Between the middles of two parts of a frame, a fiftieth of a second long each, the value goes straight.
    truth = np.array([(burns(sparks, k / 10 + np.linspace(-.02, .02, 40, endpoint=False) + .0005)).mean() for k in frames])
    alight = truth > 0
    assert alight.sum() >= 3 and (got[~alight] < 1e-3).all()
    shares = got[alight] / truth[alight]
    assert np.allclose(shares, shares.mean(), rtol=.04), "one number for all times"


def tables(monkeypatch, scene) -> dict:
    """The table that each flicker asked for is read from, by its node: the times and the values."""
    kept, flicker = {}, spark_light.flicker

    def keep(compiler, node):
        kept[id(node)] = e = flicker(compiler, node)
        return e

    monkeypatch.setattr(spark_light, "flicker", keep)
    scene.to_wire()
    return {k: (np.linspace(e.owner.domain_min, e.owner.domain_max, len(e.owner.values)), e.owner.values[:, 0]) for k, e in kept.items()}


def lamps(*sparks) -> list:
    return [P.Lamp((0, 0, 2), size=(1, 1), aim=P.ORIGIN, strength=v.flicker) for v in sparks]


def test_flicker_is_1_on_average_and_follows_the_rate(monkeypatch):
    s, pressed = P.Scene(fps=24), P.ValueTracker(1)
    steady, by_hand = P.Sparks(rate=1000), P.Sparks(rate=1000 * pressed.value, most=1000, seed=2)
    s.add(pressed, steady, by_hand, P.Sparks(), *lamps(steady, by_hand))
    s.wait(20)
    s.play(pressed.animate.set_value(.25), run_time=1)
    s.wait(20)
    got = tables(monkeypatch, s)
    assert len(got) == 2, "it is worked out where it is asked for"
    (at, v), (_, w) = (got[id(sparks._burning)] for sparks in (steady, by_hand))
    assert at[1] - at[0] == pytest.approx(1 / 48) and at[-1] > 41
    assert v.mean() == pytest.approx(1, abs=.03) and .02 < v.std() < .4
    assert w[(at > 1) & (at < 20)].mean() == pytest.approx(1, abs=.05) and w[(at > 23) & (at < 41)].mean() == pytest.approx(.25, abs=.03)


def test_flicker_of_a_blow_dies_away_and_is_0_where_there_are_no_sparks(monkeypatch):
    s, blow, stream = P.Scene(fps=24), P.Sparks(count=100, begins=1.5), P.Sparks()
    s.add(blow, *lamps(blow, stream))
    s.wait(2)
    s.add(stream)
    s.wait(2)
    s.remove(stream)
    s.wait(1)
    got = tables(monkeypatch, s)
    at, v = got[id(blow._burning)]
    assert v.max() == 1 and 1.5 < at[v.argmax()] < 1.56 and (v[at < 1.48] == 0).all() and v[-1] == 0
    late = v[at > at[v.argmax()] + .1]
    assert late[0] > 3 * late[12] > 0, "it dies away"
    at, v = got[id(stream._burning)]
    assert (v[(at < 2) | (at > 4)] == 0).all() and v[(at > 3) & (at < 4)].mean() == pytest.approx(1, abs=.2)


def test_flicker_that_cannot_be_known_is_refused():
    s, ball = P.Scene(fps=10), P.Sphere()
    sparks = P.Sparks(rate=100 * (1 + ball.live.get_center()[0]), most=1000)
    s.add(ball, sparks, *lamps(sparks))
    s.play(ball.animate.shift(P.RIGHT))
    with pytest.raises(DiagnosticError, match="flicker.*rate= follows something.*ValueTracker"):
        s.to_wire()
    s, sparks = P.Scene(fps=10), P.Sparks()
    s.add(*lamps(sparks))
    s.wait(1)
    with pytest.raises(DiagnosticError, match="flicker is read.*never on the scene.*add"):
        s.to_wire()


def test_a_copy_flickers_by_itself(monkeypatch):
    s, a = P.Scene(fps=10), P.Sparks(rate=100)
    first = a.flicker
    b = a.copy()
    assert b.flicker is not first and b._burning is not a._burning
    s.add(a, b, *lamps(a, b))
    s.wait(1)
    (_, v), (_, w) = tables(monkeypatch, s).values()
    assert np.array_equal(v, w)


# -- in a scene --------------------------------------------------------------------------------------------------------------------
def package(scene):
    return fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()


def test_a_tool_that_the_script_moves(monkeypatch):
    kept, settle = {}, moments.settle

    def settled(compiler):
        settle(compiler)
        kept.update({id(n): n.columns for n in moments._tree(compiler.core.root) if isinstance(n, Table)})

    monkeypatch.setattr(moments, "settle", settled)
    s, x, tool = P.Scene(fps=10), P.ValueTracker(0), P.Sphere(radius=.1)
    by_value = P.Sparks((x.value, 0, 1), rate=300)
    of_a_thing = P.Sparks(tool, rate=300)
    s.add(x, tool, by_value, of_a_thing)
    s.play(x.animate.set_value(4), tool.animate.shift(4 * P.RIGHT), rate_func=P.linear, run_time=2)
    s.to_wire()
    for sparks in (by_value, of_a_thing):
        assert not any(X.holds(e, *X.MOMENTS) for c in kept[id(sparks.node.table)] for e in c.formula or ())
    got = look(by_value, 1.5, kept[id(by_value.node.table)])
    there, k = got["there"], got["thrown"][:, 3]
    gone = (1 - np.exp(-k * got["age"])) / k
    from_ = (got["place"][:, 0] - got["thrown"][:, 0] * gone)[there]
    assert there.sum() > 20 and np.allclose(from_, 2 * (1.5 - got["age"][there]), atol=1e-6)


def test_what_comes_on_later_begins_then(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=10)
    first, later, blow, said = P.Sparks(), P.Sparks(), P.Sparks(count=20), P.Sparks(begins=1.2)
    s.add(first)
    s.wait(1)
    s.add(P.Group(P.Sphere(), later), blow, said)
    s.wait(1)
    film = golden.Evaluated(pld_ir, s, tmp_path)

    def since(sparks) -> list:
        return [float.fromhex(v) for v in film.node(sparks._gate, 15)["properties"]["value"]]

    assert since(first)[0] > 1e5 and since(later)[0] == pytest.approx(.5) and since(said)[0] == pytest.approx(.3)
    assert since(blow) == pytest.approx([.5, .48])


def test_they_begin_and_end_with_what_the_script_plays():
    s, ball = P.Scene(fps=10), P.Sphere()
    s.add(ball)
    falls = ball.animate(run_time=.5).shift(P.DOWN)
    s.add(P.Sparks(count=50, begins=falls.end), P.Sparks(rate=P.stops({falls.start: 0, falls.end: 400}), most=400))
    s.wait(.5)
    s.play(falls)
    s.wait(1)
    s.to_wire()
    s.to_wire(at=8)


def test_no_node_for_a_spark():
    def count(rate) -> int:
        s = P.Scene(fps=10)
        s.add(P.Sparks((0, 0, 1), P.RIGHT, floor=0, rate=rate))
        s.wait(1)
        return package(s).NodesLength()

    assert count(3000) == count(30) < 12


def test_as_one_object():
    s, wheel = P.Scene(fps=10), P.Sphere()
    sparks = P.Sparks((0, 0, 1), P.RIGHT, floor=0, strength=2)
    group = P.Group(wheel, sparks)
    assert group.width == pytest.approx(2) and sparks.strength == 2
    s.add(group)
    s.play(P.Rotate(group, P.PI / 2), run_time=1)
    s.play(sparks.animate.set(strength=5), rate_func=P.linear)
    s.play(sparks.animate.set_color(P.BLUE).set_opacity(.5))
    s.play(P.FadeOut(sparks))
    s.to_wire()
    other = sparks.copy()
    assert other.node.table is not sparks.node.table and np.array_equal(look(other, 1.0)["place"], look(sparks, 1.0)["place"])
    copies = P.Scene(fps=10)
    copies.add(P.Copies(P.Sparks((0, 0, 1)), P.Rows(place=[(0, 0, 0), (3, 0, 0)])))
    copies.wait(1)
    copies.to_wire()


def test_their_strength_is_animated(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=10)
    sparks = P.Sparks(strength=1, key="sparks")
    s.add(sparks)
    s.play(sparks.animate.set(strength=3), rate_func=P.linear)
    film = golden.Evaluated(pld_ir, s, tmp_path)
    assert film.prop("sparks", "emission", 5) == pytest.approx([2, 2, 2])


@pytest.mark.parametrize("words, says", [
    (dict(speed=(5, 2)), "speed=.*the smaller first"), (dict(speed=0), "speed="), (dict(lasts=(.1, .2, .3)), "lasts="), (dict(size=-1), "size="),
    (dict(spread=4), "spread=.*P.PI"), (dict(direction=(0, 0, 0)), "no direction.*spread=P.PI"), (dict(falls=-1), "falls="), (dict(seed=-1), "seed="),
    (dict(rate=0), "rate="), (dict(rate=P.ValueTracker(3).value), "most="), (dict(rate=300, most=400), "Leave it out"), (dict(rate=300, count=5), "Give one"),
    (dict(count=0), "count="), (dict(count=2.5), "count="), (dict(rate=1e7), "at once"), (dict(begins="soon"), "begins=.*moment"), (dict(floor="low"), "floor="), (dict(bursts=2), "bursts="),
    (dict(spread=P.ValueTracker(1).value), "spread=.*rate=, may follow"), (dict(strength=-1), "strength=")], ids=str)
def test_what_it_cannot_be_is_named(words, says):
    with pytest.raises(DiagnosticError, match=says):
        P.Sparks(**words)


def test_what_is_said_as_they_are_made_is_read_and_not_set():
    s, sparks = P.Scene(fps=10), P.Sparks((0, 0, 1), P.RIGHT, rate=50, floor=0)
    assert sparks.rate == 50 and sparks.at == (0, 0, 1) and sparks.copy().floor == 0
    s.add(sparks)
    for change in (lambda: sparks.set(rate=60), lambda: s.play(sparks.animate.set(rate=60))):
        with pytest.raises(DiagnosticError, match="rate is said where they are made.*most="):
            change()
    with pytest.raises(DiagnosticError, match="floor is said where they are made.*beside these"):
        sparks.floor = 1


def test_a_colour_is_what_they_cool_to_and_no_drawing_becomes_of_them():
    s = P.Sparks(color=P.RED)
    assert s.get_color() == P.RED and srgb_to_linear(P.RED)[0] > 0
    with pytest.raises((NotImplementedError, DiagnosticError)):
        s.set_fill(P.RED, 1)
