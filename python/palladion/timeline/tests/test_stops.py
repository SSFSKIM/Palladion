"""`P.stops`: a value through stops in time (`timeline/through_stops.py`), its curve against one worked out by other means, and
what takes a value against the built package."""

from __future__ import annotations

import copy
import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.core.lighting import _Start
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.paint.gradients import LinearGradient, Stop
from palladion.plot.regions import at_base
from palladion.three_d.facing import starts
from palladion_materializer.blobstore.local import BlobStore

from .oneframe_plugin import Builder, compare
from .test_camera_emitters import daemon  # noqa: F401 (private build runtime)

FPS = 30


@pytest.fixture(autouse=True)
def _reads_let_go():
    theme = P.current_theme()
    yield
    P.set_theme(theme)
    plain_reads.HOOK[0] = None


_OPS = {Op.Add: np.add, Op.Sub: np.subtract, Op.Mul: np.multiply, Op.Div: np.divide, Op.Min: np.minimum, Op.Max: np.maximum,
        Op.Lt: np.less, Op.Le: np.less_equal, Op.Select: np.where, Op.Exp: np.exp, Op.Pow: np.power, Op.Neg: np.negative,
        Op.And: np.logical_and}


def at(e, t, reads=None) -> np.ndarray:
    """What an expression is at each of the times `t`, by numpy's operations."""
    t = np.asarray(t, float)
    if not isinstance(e, X.Expr):
        return np.full(t.shape, float(e))
    done: dict = {}

    def value(e):
        if id(e) not in done:
            done[id(e)] = (e.value if e.op == Op.Const else t if e.op == Op.Time else reads(e, t) if e.op == Op.Read
                           else _OPS[e.op](*map(value, e.args)))
        return done[id(e)]

    with np.errstate(all="ignore"):
        return np.broadcast_to(value(e), t.shape).astype(float)


def nodes(*exprs) -> list:
    g = X.Graph()
    for e in exprs:
        g.index(X.lift(e))
    return g.nodes


def nested(e) -> int:
    """How many choices stand one in another."""
    deep: dict = {}
    for x in nodes(e):
        deep[id(x)] = max((deep[id(a)] for a in x.args), default=0) + (x.op == Op.Select)
    return max(deep.values())


def by_equations(t, v) -> callable:
    """The curve by its own definition: between two stops the polynomial of the fifth degree, from six linear equations."""
    rise = np.diff(v) / np.diff(t)
    slope = [0, *(2 / (1 / a + 1 / b) if a * b > 0 else 0 for a, b in zip(rise, rise[1:])), 0]
    parts = []
    for i, d in enumerate(np.diff(t)):
        k = np.arange(6)
        rows = [[0. ** n for n in k], [0, 1, 0, 0, 0, 0], [0, 0, 2, 0, 0, 0], np.ones(6), k, k * (k - 1)]
        parts.append(np.linalg.solve(np.array(rows, float), [v[i], slope[i] * d, 0, v[i + 1], slope[i + 1] * d, 0]))

    def curve(s):
        s = np.clip(s, t[0], t[-1])
        i = np.clip(np.searchsorted(t, s, "right") - 1, 0, len(parts) - 1)
        u = (s - np.asarray(t)[i]) / np.diff(t)[i]
        return sum(np.asarray(parts)[i, n] * u ** n for n in range(6))

    return curve


def random_stops(rng, count: int) -> dict:
    """Uneven times, now and then two nearly at once, and values of which many are equal or turn."""
    steps = np.exp(rng.uniform(-6, 2, count - 1))
    v = rng.choice([1e-3, 1, 5e4]) * np.round(rng.normal(size=count), 1)
    v = np.where(rng.random(count) < .3, np.roll(v, 1), v)
    return dict(zip((rng.uniform(-3, 3) + np.concatenate([[0], np.cumsum(steps)])).tolist(), v.tolist()))


# -- the curve -----------------------------------------------------------------------------------------------------------
def test_between_two_stops_it_never_turns() -> None:
    """The bound that `through_stops` is built on: of a rise of 1 the slopes at both ends are at most 2, and then the slope
    between is never below 0. Just above it is, so nothing less would do."""
    u = np.linspace(0, 1, 2001)
    f = lambda u: (1 - u) ** 2 * (5 * u + 1) * (3 * u - 1)
    slope = lambda p, q: 30 * u**2 * (1 - u) ** 2 - p * f(u) - q * f(1 - u)
    assert min(slope(p, q).min() for p in np.linspace(0, 2, 21) for q in np.linspace(0, 2, 21)) >= 0
    assert slope(2.6, 0).min() < 0 and slope(2.2, 2.2).min() < 0
    rng = np.random.default_rng(1)
    for a, b in np.exp(rng.uniform(-20, 20, (200, 2))):
        assert 0 <= 2 * a * (b / (a + b)) <= 2 * min(a, b) * (1 + 1e-12)


@pytest.mark.parametrize("seed", range(60))
def test_random_stops(seed) -> None:
    rng = np.random.default_rng(seed)
    places = random_stops(rng, int(rng.choice([2, 3, 4, 7, 20, 60])))
    t, v = np.array([*places]), np.array([*places.values()])
    e = P.stops(places)
    np.testing.assert_array_equal(at(e, t), v)  # a stop's own number, not one near it
    np.testing.assert_array_equal(at(e, [t[0] - 1, t[0] - 1e-9, t[-1] + 1e-9, t[-1] + 100]), [v[0], v[0], v[-1], v[-1]])
    size = np.abs(v).max() or 1
    for i in range(len(t) - 1):
        got = at(e, np.linspace(t[i], t[i + 1], 101)[:-1])
        assert got.min() >= min(v[i], v[i + 1]) - 1e-15 * size and got.max() <= max(v[i], v[i + 1]) + 1e-15 * size
        assert (np.diff(got) * np.sign(v[i + 1] - v[i]) >= -1e-15 * size).all()
        assert v[i] != v[i + 1] or np.ptp(got) == 0
    s = np.sort(rng.uniform(t[0] - 1, t[-1] + 1, 500))
    np.testing.assert_allclose(at(e, s), by_equations(t, v)(s), rtol=0, atol=1e-10 * size)


def test_no_jump_in_value_slope_or_turning() -> None:
    places = {0: 1, 1: 2, 1.7: 6, 4: 6.5, 5: 3, 6: 3, 7: -2}
    e, h = P.stops(places), 1e-5
    for t in places:
        before, after = at(e, t - h * np.arange(4)), at(e, t + h * np.arange(4))
        for d in range(3):  # value, slope, acceleration, from either side
            a, b = np.diff(before, d)[0] * (-1) ** d / h**d, np.diff(after, d)[0] / h**d
            assert a == pytest.approx(b, abs=.02)
    slope = lambda t: float(np.diff(at(e, [t - 1e-6, t + 1e-6]))[0]) / 2e-6
    assert [slope(t) for t in (0, 4, 5, 6, 7)] == pytest.approx([0] * 5, abs=1e-3)
    assert slope(1) > 1 and slope(1.7) > .3  # and it goes through the others without stopping


@pytest.mark.parametrize("count", [2, 5, 33, 200, 600])
def test_hundreds_of_stops_are_chosen_by_halves(count) -> None:
    rng = np.random.default_rng(count)
    e = P.stops(dict(enumerate(rng.normal(size=count).tolist())))
    assert nested(e) <= math.ceil(math.log2(count)) + 1
    assert len(nodes(e)) < 16 * count + 30


def test_the_default_lamps_ask_only_for_the_part_that_a_row_starts_in() -> None:
    """They look at 256 rows of a table as the scene starts, each by itself, in Python: 200 stops cost them no more than a few."""
    start = _Start()
    places = {k - 60.5: float(k % 7) for k in range(200)}
    assert start.at_start(P.stops(places)) == at(P.stops(places), 0) and len(start.memo) < 100


def test_values_that_do_not_change_are_numbers() -> None:
    assert P.stops({3: 5}) == 5.0 and P.stops({0: 2, 1: 2, 7: 2}) == 2.0
    assert P.stops({0: P.RED, 4: P.RED}) == P.RED and P.stops({1: "#ff0000"}, mix="linear") == P.PURE_RED
    assert P.stops({0: P.UP, 1: (0, 1)}).tolist() == [0, 1, 0]
    assert P.stops({0: 1, 1: 3}, time=.5) == 2.0 and P.stops({0: P.LEFT, 1: P.RIGHT}, time=9).tolist() == [1, 0, 0]


def test_what_holds_is_one_number() -> None:
    """A frame that holds is the frame before it, bit for bit, also where the values are no round ones."""
    e = P.stops({0: .1, 1: .3, 2: .3, 3: .7}, ratio=True)
    assert set(at(e, np.linspace(1, 2, 77))) == {.3} and set(at(e, np.linspace(3, 9, 77))) == {.7}


# -- by equal factors ---------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("sign", [1, -1])
def test_by_equal_factors(sign) -> None:
    places = {0: 3, 1.5: 3.2, 5: 90, 8: 80}
    e, t = P.stops({k: sign * v for k, v in places.items()}, ratio=True), np.linspace(-1, 9, 400)
    np.testing.assert_allclose(np.log(sign * at(e, t)), at(P.stops({k: math.log(v) for k, v in places.items()}), t), atol=1e-12)
    np.testing.assert_array_equal(at(e, [*places]), [sign * v for v in places.values()])
    assert at(P.stops({0: 1, 2: 100}, ratio=True), 1) == pytest.approx(10)


# -- points and colours -------------------------------------------------------------------------------------------------
def test_points_go_component_by_component() -> None:
    places = {0: (0, 0, 0), 4: (9, 2, 0), 6: np.array([12., 2, 1])}
    p, t = P.stops(places), np.linspace(-1, 7, 90)
    for k in range(3):
        np.testing.assert_array_equal(at(p[k], t), at(P.stops({s: float(v[k]) for s, v in places.items()}), t))
    assert at((p + P.UP)[1], 5) == 3 and at(P.stops({0: (0, 1), 2: (4, 1)})[0], 1) == 2 and len(P.stops({0: (0, 1), 2: (4, 1)})) == 2
    assert [float(at(x, 2)) for x in P.stops({0: P.LEFT, 2: (3, 1)})] == [3, 1, 0]


@pytest.mark.parametrize("mix", ["oklab", "srgb", "linear", None])
def test_colours_mix_as_a_gradient_mixes_them(mix) -> None:
    c = P.stops({0: "#0044ff", 2: (1., .8, 0.), 3: P.WHITE}, **({} if mix is None else {"mix": mix}))
    gradient = LinearGradient("#0044ff", (1., .8, 0.), mix=mix or "oklab")
    for t in np.linspace(0, 2, 9):
        way = at(P.stops({0: 0, 2: 1}), t)
        if t in (0, 2):
            np.testing.assert_allclose([at(x, t) for x in c], gradient.stops[int(t / 2)].color, atol=1e-12)
        elif mix == "linear":  # its slope at 2 s isn't 0, so only what every curve through the stops has
            assert 0 < way < 1
    two, s = P.stops({0: "#0044ff", 2: (1., .8, 0.)}, mix=mix), np.linspace(0, 2, 9)
    for t in s:
        between = gradient._between(Stop(0, gradient.stops[0].color), Stop(1, gradient.stops[1].color), float(at(P.stops({0: 0, 2: 1}), t)))
        np.testing.assert_allclose([at(x, t) for x in two], between.color, atol=1e-9)


def test_every_form_of_a_colour_and_none_outside_its_range() -> None:
    rng = np.random.default_rng(3)
    forms = [P.RED, "#0a0", "GOLD", P.Color("#123456"), P.ManimColor((1., 0., 1.))]
    c, t = P.stops(dict(enumerate(forms))), np.arange(5.)
    np.testing.assert_allclose([at(x, t) for x in c], np.transpose([tuple(P.ManimColor(f)) for f in forms]), atol=1e-9)
    corners = {float(k): tuple(map(float, v)) for k, v in enumerate(rng.integers(0, 2, (40, 3)))}
    for mix in ("oklab", "srgb", "linear"):
        got = np.array([at(x, np.linspace(0, 39, 4000)) for x in P.stops(corners, mix=mix)])
        assert 0 <= got.min() < 1e-12 and 1 - 1e-12 < got.max() <= 1
    assert isinstance(P.stops({0: (1., 0., 0.), 1: (0., 0., 1.)}), np.ndarray)  # three plain numbers are a point
    assert not isinstance(P.stops({0: (1., 0., 0.), 1: P.BLUE}), np.ndarray)


def test_a_colour_of_the_theme_follows_it() -> None:
    day = P.Theme(coat="#d8573c", ink="#2b1d2f")
    s = P.Scene(theme=day)
    s.add(dot := P.Dot())
    dot.set_fill(P.stops({0: "coat", 1: P.WHITE}))
    c = dot.get_fill_color()
    starts = lambda e, t: e.owner.node.base("value")[0]
    np.testing.assert_allclose([at(x, 0, starts) for x in c], P.Color("#d8573c"), atol=1e-9)
    np.testing.assert_allclose([at(x, 5, starts) for x in c], (1, 1, 1), atol=1e-9)
    s.wait(1)
    s.play(s.animate.set_theme(day.but(coat=P.BLUE)))
    s.to_wire()


# -- what follows a value -----------------------------------------------------------------------------------------------
def test_a_stop_may_follow_a_value() -> None:
    h = P.ValueTracker(2)
    now = lambda e, t: 7.0
    for places in ({0: 1, 1: h.get_value(), 3: 9}, {0: h.get_value(), 1: 4, 2: 4}):
        fixed = {k: 7.0 if isinstance(v, X.Expr) else v for k, v in places.items()}
        t = np.linspace(-1, 4, 60)
        np.testing.assert_allclose(at(P.stops(places), t, now), at(P.stops(fixed), t), atol=1e-12)


# -- what is refused ----------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("given, says", [
    (dict(places={}), "no stop"),
    (dict(places=[(0, 1), (1, 2)]), "a dict of what the value is at which second"),
    (dict(places={1: 1, 0: 2}), "0 s comes after 1 s"),
    (dict(places={0: 1, 2: 1, 2 + 1e-12: 2}), r"two values at one moment.*X\.where\(X\.time\(\) < 2, 1, 5\)"),
    (dict(places={0: 1, 1: P.RED}), "a number at 0 s and a colour at 1 s"),
    (dict(places={0: P.UP, 1: 3}), "a point at 0 s and a number at 1 s"),
    (dict(places={0: P.RED, 1: (1, 2)}), "a colour at 0 s and a point at 1 s"),
    (dict(places={0: None}), "at 0 s is None, not a number"),
    (dict(places={0: True}), "at 0 s is True"),
    (dict(places={0: 1, 1: math.nan}), "at 1 s is nan"),
    (dict(places={0: (1, 2, 3, 4)}), "a tuple of 4, not a number, a point of 2 or 3"),
    (dict(places={0: P.Dot()}), r"a Dot.*get_center\(\)"),
    (dict(places={0: P.ValueTracker(1)}), r"a ValueTracker.*get_value\(\)"),
    (dict(places={0: "#ffffff66"}), "lets light through"),
    (dict(places={0: P.LinearGradient(P.RED, P.BLUE)}), "stops of their own"),
    (dict(places={0: "blurple"}), "blurple"),
    (dict(places={"0": 1}), "seconds, or a point of the timeline"),
    (dict(places={math.inf: 1}), "finite"),
    (dict(places={P.Wait(1): 1}), r"a Wait is not a point in time; write its `\.start` or its `\.end`"),
    (dict(places={X.time(): 1}), r"time=X\.time\(\) - row\.late"),
    (dict(places={0: 1, 1: 0}, ratio=True), "no factor leads to the 0 at 1 s"),
    (dict(places={0: 1, 1: -2}, ratio=True), "none leads from 1 at 0 s to -2 at 1 s"),
    (dict(places={0: P.UP, 1: P.LEFT}, ratio=True), "these are points"),
    (dict(places={0: P.RED, 1: P.BLUE}, ratio=True), "these are colours"),
    (dict(places={0: 1, 1: X.time()}, ratio=True), "stops for the factor"),
    (dict(places={0: 1, 1: 2}, mix="oklab"), "these are numbers"),
    (dict(places={0: P.RED, 1: P.BLUE}, mix="hsv"), "mix is one of 'oklab', 'srgb', 'linear'"),
    (dict(places={0: 1, 1: 2}, time=P.Wait(1)), r"time=X\.time\(since=go\)"),
    (dict(places={0: 1, 1: 2}, time=P.ValueTracker(1)), r"get_value\(\)"),
    (dict(places={0: 1, 1: 2}, time="now"), "a number or a formula"),
    (dict(places={0: 1, 1: 2}, time=math.nan), "not nan"),
], ids=lambda v: v if isinstance(v, str) else "")
def test_what_is_refused_in_the_authors_words(given, says) -> None:
    with pytest.raises((TypeError, ValueError), match=f"(?s)(stops|blurple).*{says}" if says != "blurple" else says):
        P.stops(**given)


def test_what_a_refusal_says_to_write_works() -> None:
    jumps = X.where(X.time() < 2, 1, 5)
    assert at(jumps, [1.9, 2]).tolist() == [1, 5]
    go = P.Wait(1)
    assert isinstance(P.stops({0: 0, 1: 5}, time=X.time(since=go)), X.Expr)
    assert isinstance(P.stops({go.start: 0, go.end: 5}), X.Expr)
    factor = P.stops({0: 1, 1: 4}, ratio=True) * P.ValueTracker(2).get_value()
    assert at(factor, 1, lambda e, t: 2) == 8


# -- in a film ----------------------------------------------------------------------------------------------------------
def test_what_takes_a_value_takes_stops(pld_ir) -> None:
    """Properties in the constructor and after, `.set(...)`, a place, a colour, a tracker, an updater, the camera's frame:
    each frame as the curve says."""
    s = P.Scene(fps=FPS)
    wide = {0: 1, 1: 4, 2: 2}
    x = P.ValueTracker(P.stops(wide), key="x")
    dot = P.Dot(P.stops({0: P.LEFT, 2: 2 * P.RIGHT}), key="dot")
    ring = P.Circle(1, stroke_width=P.stops(wide), key="ring").set_stroke(P.stops({0: P.RED, 2: P.BLUE}, mix="srgb"))
    box = P.Square(1, fill_opacity=P.stops({0: 0, 1: 1}), key="box")
    box.set(fill_color=P.stops({0: "#000000", 2: "#ffffff"}, mix="srgb"))
    turned = P.Line(P.ORIGIN, P.RIGHT, key="turned").rotate(P.stops({0: 0, 2: 90}) * P.DEGREES, about_point=P.ORIGIN)
    led = P.Dot(key="led").add_updater(lambda m: m.move_to([P.stops({0: 1, 1: 4, 2: 2}), 0, 0]))
    s.add(x, dot, ring, box, turned, led)
    s.wait(2.5)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    middle = lambda key, f: (film.points(key, f).min(0) + film.points(key, f).max(0)) / 2
    for f in range(0, 75, 7):
        t = f / FPS
        w, way = float(at(P.stops(wide), t)), float(at(P.stops({0: 0, 2: 1}), t))
        assert film.prop("x", "value", f)[0] == w
        np.testing.assert_allclose(middle("dot", f), (-1 + 3 * way, 0, 0), atol=1e-9)
        np.testing.assert_allclose(film.style("ring", f)[4:7], np.array(P.RED) + way * (np.array(P.BLUE) - P.RED), atol=1e-9)
        assert film.style("ring", f)[8] == pytest.approx(w)
        np.testing.assert_allclose(film.style("box", f)[:4], (way, way, way, at(P.stops({0: 0, 1: 1}), t)), atol=1e-9)
        np.testing.assert_allclose(film.points("turned", f)[-1], (math.cos(way * P.PI / 2), math.sin(way * P.PI / 2), 0), atol=1e-9)
        np.testing.assert_allclose(middle("led", f), (w if f else 0, 0, 0), atol=1e-9)  # an updater begins with the second frame


def test_animations_go_on_from_it(pld_ir) -> None:
    """An animation of what stops move starts where they have it, and one to a value of stops ends on it."""
    s = P.Scene(fps=FPS)
    dot, other = P.Dot(P.stops({0: P.ORIGIN, 1: 2 * P.RIGHT}), key="dot"), P.Dot(key="other")
    s.add(dot, other)
    s.wait(1)
    s.play(dot.animate.shift(P.UP), other.animate.move_to(P.stops({1: P.LEFT, 2: 3 * P.LEFT})))
    s.wait(.5)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    middle = lambda key, f: (film.points(key, f).min(0) + film.points(key, f).max(0)) / 2
    np.testing.assert_allclose([middle("dot", 30), middle("dot", 74)], [(2, 0, 0), (2, 1, 0)], atol=1e-9)
    np.testing.assert_allclose(middle("other", 74), (-3, 0, 0), atol=1e-9)


def test_a_read_on_a_line_answers_for_that_moment_and_goes_along() -> None:
    """As a read of whatever follows the time does; what a number shows then is in `tex/tests/test_number_reads.py`."""
    s = P.Scene(fps=FPS)
    dot = P.Dot(P.stops({0: P.ORIGIN, 2: 4 * P.RIGHT}))
    s.add(dot)
    s.wait(1)
    label = P.Square(1).next_to(dot, P.RIGHT, buff=0)
    for t, x in ((1, 2), (2, 4), (9, 4)):
        assert at(dot.get_center()[0], t) == pytest.approx(x)
        assert at(label.get_left()[0], t) == pytest.approx(x + P.Dot().width / 2)


def test_copies_have_it_too(pld_ir) -> None:
    s = P.Scene(fps=FPS)
    s.add(dot := P.Dot(P.stops({0: P.ORIGIN, 1: P.RIGHT}), key="dot"))
    other = dot.copy().shift(P.UP)
    other.node.key = "other"
    again = copy.deepcopy(dot)
    again.node.key = "again"
    s.add(other, again)
    s.wait(1)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in (0, 11, 29):
        np.testing.assert_allclose(film.points("other", f) - film.points("dot", f), np.broadcast_to(P.UP, film.points("dot", f).shape), atol=1e-12)
        np.testing.assert_array_equal(film.points("again", f), film.points("dot", f))


def test_rows_and_their_copies(pld_ir) -> None:
    """A formula of a row, each a little later, where a table is refused; values that are the row's own."""
    late = np.array([0., .3, .9])
    rows = P.Rows(late=late, far=[1., 2., 3.], size=lambda r: P.stops({0: .1, 1: r.far, 2: .5}, time=X.time() - r.late),
                  place=lambda r: P.stops({0: (0, 0, 0), 2: (3, 1, 0)}, time=X.time() - r.late),
                  tint=lambda r: P.stops({0: P.RED, 1: P.BLUE}, time=X.time() - r.late))
    s = P.Scene(fps=FPS)
    s.add(P.Copies(lambda r: P.Sphere(radius=1, color=r.tint), rows))
    s.wait(3)
    assert pld_ir.build(s).returncode == 0
    for k in range(3):
        row, t = rows[k], np.linspace(0, 3, 40)
        np.testing.assert_allclose(at(row.size, t), at(P.stops({0: .1, 1: float(k + 1), 2: .5}), t - late[k]), atol=1e-12)
        np.testing.assert_allclose(at(row.place[0], t), at(P.stops({0: 0, 2: 3}), t - late[k]), atol=1e-12)


def test_the_same_package_from_two_builds() -> None:
    def wire():
        s = P.Scene(fps=FPS)
        go = P.Create(P.Circle())
        s.add(P.Dot(P.stops({0: P.ORIGIN, 1: P.UP, 3: P.LEFT})), P.ValueTracker(P.stops({0: 1, go.end + .5: 2})))
        s.wait(.5)
        s.play(go)
        s.wait(1)
        return s.to_wire()

    assert wire() == wire()


# -- stops at moments of the script -------------------------------------------------------------------------------------
def test_stops_at_moments_of_the_script(pld_ir) -> None:
    """Numbers, points and colours, by factors and by a clock of their own: as the same stops are in seconds, once those are
    known. The seconds are the scene's."""
    s = P.Scene(fps=FPS)
    s.add(mark := P.Dot())
    go, then = mark.animate(run_time=1.2).shift(P.UP), P.Create(P.Circle(), run_time=.8)
    made = {"n": ({0: 1, go.start: 3, go.end + .5: 2, 9: 7}, {}), "f": ({go.start: 3, then.end: 90}, {"ratio": True}),
            "c": ({go.start: 0, then.start - .1: 5}, {"time": X.time() - .3}), "s": ({0: 0, .7: 1}, {"time": X.time(since=go)})}
    s.add(*(P.ValueTracker(P.stops(p, **k), key=name) for name, (p, k) in made.items()))
    s.add(P.Dot(P.stops({go.start: P.LEFT, then.end: P.UR}), key="dot"),
          P.Square(key="box", stroke_opacity=0, fill_opacity=1, fill_color=P.stops({go.start: P.RED, then.end: P.BLUE})))
    s.wait(.7)
    s.play(go)
    s.play(then)
    s.wait(1)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    when = {repr(p): t for p, t in ((go.start, .7), (go.end + .5, 2.4), (then.end, 2.7), (then.start - .1, 1.8))}
    told = lambda places: {k if isinstance(k, (int, float)) else when[repr(k)]: v for k, v in places.items()}
    for f in (0, 21, 30, 50, 72, 81, 105):
        t = f / FPS
        assert film.prop("n", "value", f)[0] == pytest.approx(at(P.stops(told(made["n"][0])), t), abs=1e-7)
        assert film.prop("f", "value", f)[0] == pytest.approx(at(P.stops({.7: 3, 2.7: 90}, ratio=True), t), abs=1e-6)
        assert film.prop("c", "value", f)[0] == pytest.approx(at(P.stops({.7: 0, 1.8: 5}), t - .3), abs=1e-7)
        assert film.prop("s", "value", f)[0] == pytest.approx(at(P.stops({0: 0, .7: 1}), t - .7), abs=1e-7)
        points = film.points("dot", f)
        np.testing.assert_allclose((points.min(0) + points.max(0)) / 2, [at(x, t) for x in P.stops({.7: P.LEFT, 2.7: P.UR})], atol=1e-7)
        np.testing.assert_allclose(film.style("box", f)[:3], [at(x, t) for x in P.stops({.7: P.RED, 2.7: P.BLUE})], atol=1e-7)


def test_a_stop_on_a_word(pld_ir, tmp_path) -> None:
    """It comes when the word does, however the text before it is changed."""
    ends = []
    for i, text in enumerate(("one two three four", "one and a half and then two three four")):
        s = P.Scene(fps=FPS)
        s.rehearse, s.blob_store = True, BlobStore(tmp_path / f"blobs{i}")
        voice, dot = s.narrate("voice", text), P.Dot(key="dot")
        s.add(P.ValueTracker(P.stops({0: 0, voice.cue("two"): 1, voice.end: 4}), key="x"))
        s.play(voice, P.FadeIn(dot).at(voice.cue("two")))
        s.wait(1)
        film = Evaluated(pld_ir.exe, s, pld_ir.tmp, f"film{i}")
        x = [film.prop("x", "value", f)[0] for f in range(len(film.frames))]
        first = next(f for f in range(len(x)) if film.visible("dot", f))
        assert x[0] == 0 and x[-1] == 4 and (np.diff(x) >= 0).all() and x[first - 2] < 1 <= x[first] + 1e-9
        assert x[-31] == pytest.approx(4, abs=1e-3)  # the voice ends a second before the scene
        ends.append(first)
    assert ends[0] != ends[1]


def test_rows_read_moments_too(pld_ir) -> None:
    """A formula of a row whose stops or whose clock are of an action: what a row then is, on the wire."""
    s = P.Scene(fps=FPS)
    go = P.Wait(1)
    rows = P.Rows(late=[0., .3], size=lambda r: P.stops({go.start: .5, go.end: 2}, time=X.time() - r.late),
                  place=lambda r: (P.stops({0: 0, 1: 3}, time=X.time(since=go) - r.late), r.number, 0))
    s.add(P.Copies(P.Cube(1), rows), P.ValueTracker(rows[1].size, key="size"), P.ValueTracker(rows[1].place[0], key="place"))
    s.play(P.Wait(.5))
    s.play(go)
    s.wait(1)
    assert pld_ir.build(s).returncode == 0
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in (0, 24, 40, 74):
        assert film.prop("size", "value", f)[0] == pytest.approx(at(P.stops({.5: .5, 1.5: 2}), f / FPS - .3), abs=1e-7)
        assert film.prop("place", "value", f)[0] == pytest.approx(at(P.stops({.5: 0, 1.5: 3}), f / FPS - .3), abs=1e-7)


@pytest.mark.parametrize("places, says", [
    (lambda a, b: {b.start: 0, a.start: 1}, r"the times rise from stop to stop, and Wait\.start \(0 s\) comes after Wait\.start \(1 s\)"),
    (lambda a, b: {0: 0, a.start: 1}, r"two values at one moment, 0 s and Wait\.start \(0 s\)"),
    (lambda a, b: {a.end: 0, b.start: 1}, r"two values at one moment, Wait\.end \(1 s\) and Wait\.start \(1 s\)"),
    (lambda a, b: {b.end: 0, 1.5: 1}, r"1\.5 s comes after Wait\.end \(3 s\)"),
])
def test_moments_out_of_order_are_refused_at_the_authors_line(places, says) -> None:
    s, a, b = P.Scene(fps=FPS), P.Wait(1), P.Wait(2)
    s.add(P.ValueTracker(P.stops(places(a, b))))
    s.play(a)
    s.play(b)
    with pytest.raises(DiagnosticError, match=rf"(?s)test_stops\.py:\d+: TIMING_CONFLICT.*{says}"):
        s.to_wire()


def test_a_moment_of_no_scene_is_refused() -> None:
    s = P.Scene(fps=FPS)
    s.add(P.ValueTracker(P.stops({0: 0, P.Wait(1).end: 1})))
    s.wait(1)
    with pytest.raises(ValueError, match="not in this scene's timeline"):
        s.to_wire()


def test_before_the_build_a_moment_is_not_known() -> None:
    """What such a value starts as is known, and placed by; later it is refused by name."""
    go = P.Wait(1)
    dot = P.Dot(P.stops({go.start: P.RIGHT, go.end: 3 * P.RIGHT}))
    beside = P.Square(1).next_to(dot, P.RIGHT, buff=0)  # goes along, as beside anything that follows a value
    assert X.holds(beside.get_left()[0], X.STOPS)
    square = P.Square(P.stops({0: 1, go.end: 3}))
    assert float(at_base(square.width, "a square")) == 1
    for unknown in (P.stops({go.start: 0, go.end: 1}, time=X.time() + 5), P.stops({go.start - 1: 0, go.end: 1}), P.stops({-2: 0, go.end: 1})):
        with pytest.raises(NotImplementedError, match=r"(?s)test_stops\.py:\d+: what it is at .* only the build knows when those are.*first stop"):
            at_base(unknown, "a value")
        assert starts([unknown, 1.0]) is None  # as the axes of a 3D scene ask it of the camera
    assert starts([P.stops({go.start + 1: 5, go.end: 1})]) == [5]


def test_a_camera_whose_start_only_the_build_knows(pld_ir) -> None:
    """All of it may be moving as the film begins; where a drawing stands in the world the angle it sees says how large that is
    drawn, and is to be known."""
    def scene(thing, **camera):
        s = P.Scene(fps=10)
        go = P.Wait(1)
        s.camera.set(**{k: P.stops({t(go) if callable(t) else t: v for t, v in places.items()}) for k, places in camera.items()})
        s.add(thing)
        s.play(go)
        return s

    end = lambda go: go.end
    early = lambda go: go.start - 1
    assert pld_ir.build(scene(P.Sphere(), distance={-2: 5, end: 9}, azimuth={early: 0, end: 1}, elevation={-1: 0, end: 1})).returncode == 0
    drawn = lambda: P.Square().at_distance(9)
    assert pld_ir.build(scene(drawn(), fov={0: .4, end: 1.2})).returncode == 0
    for first in (-2, early):
        with pytest.raises(DiagnosticError, match=r"(?s)SOLID_INVALID: camera\.fov: .*test_stops\.py:\d+.*first stop"):
            scene(drawn(), fov={first: .4, end: 1.2}).to_wire()


@pytest.mark.parametrize("first", ["0", "go.start"])
def test_an_updater_writes_stops_at_moments(pld_ir, first) -> None:
    s = P.Scene(fps=FPS)
    go = P.Wait(1)
    x = P.stops({0 if first == "0" else go.start: 0, go.end: 3})
    s.add(set_ := P.Dot(key="set").add_updater(lambda m: m.move_to([x, 0, 0])),
          grows := P.Dot(P.UP, key="grows").add_updater(lambda m, dt: m.shift([x * dt, 0, 0])),
          P.Dot(P.DOWN).add_updater(lambda m, dt: m.set_opacity(.5)))  # one that writes numbers alone, beside them
    s.wait(.5)
    s.play(go)
    s.wait(.5)
    film, begins = Evaluated(pld_ir.exe, s, pld_ir.tmp), 0 if first == "0" else .5
    middle = lambda key, f: (film.points(key, f)[:, 0].min() + film.points(key, f)[:, 0].max()) / 2
    v = at(P.stops({begins: 0, 1.5: 3}), np.arange(len(film.frames)) / FPS)
    np.testing.assert_allclose([middle("set", f) for f in range(1, len(v))], v[1:], atol=1e-7)
    np.testing.assert_allclose(middle("grows", len(v) - 1), v[1:].sum() / FPS, atol=1e-6)


def test_what_a_row_was_a_moment_ago_is_what_is_refused_not_a_value_or_the_stops_beside_it() -> None:
    def scene(of) -> P.Scene:
        s, t, go = P.Scene(fps=FPS), P.ValueTracker(0), P.Wait(1)
        rows = P.Rows(2, late=[.1, .5], goes=lambda r: X.time() * r.number, place=lambda r: (P.stops({go.start: 0, go.end: 3}), of(t, r), r.number))
        s.add(t, P.Copies(P.Cube(1), rows))
        s.play(go)
        return s

    for ago in (lambda t, r: X.ago(t.get_value(), .5), lambda t, r: X.ago(t.get_value(), r.late)):
        scene(ago).to_wire()
    with pytest.raises(NotImplementedError, match=r"^ago\(\.\.\.\) in a value the timeline"):
        scene(lambda t, r: X.ago(r.goes, .5)).to_wire()


# -- a frame alone, and what a layer does ------------------------------------------------------------------------------
@pytest.mark.usefixtures("needs_solver", "daemon")
def test_a_frame_alone_is_the_films(tmp_path) -> None:
    s = P.Scene(fps=10)
    go = P.Create(P.Circle())
    s.add(P.Dot(P.stops({0: P.LEFT, 1: P.UP, 2.5: P.RIGHT})), P.Square(P.stops({go.start: 1, go.end: 2, go.end + .8: .5}, ratio=True), color=P.stops({0: P.RED, go.end: P.BLUE})))
    s.wait(1)
    s.play(go)
    s.wait(1.5)
    got = compare(s, Builder(tmp_path.resolve()), 12)
    assert got["moves"] > 20 and not got["wrong"] and got["whole_same"], got


@pytest.mark.usefixtures("needs_solver", "daemon")
@pytest.mark.parametrize("azimuth", [lambda go: P.stops({-1: 0, go.end: 1}), lambda go: .3 + P.time(since=go.end),
                                     lambda go: X.ago(1 + P.time() + P.time(since=go.start), .5)], ids=["stops", "since", "ago"])
def test_a_frame_alone_is_lit_as_the_film_is_where_a_moment_says_what_the_camera_starts_as(tmp_path, azimuth) -> None:
    """The lamps of a scene without any stand by the camera of its start, which is known once the film's times are."""
    s = P.Scene(fps=10)
    go = P.Wait(1)
    s.camera.set(azimuth=azimuth(go))
    s.add(P.Sphere())
    s.play(go)
    got = compare(s, Builder(tmp_path.resolve()), 3)
    assert not got["wrong"] and not got["none"] and got["whole_same"]


def test_a_layers_own_time_and_a_moment_ago(pld_ir) -> None:
    s = P.Scene(fps=FPS)
    inner = P.Dot([X.time(), 0, 0], key="inner")
    go = P.Wait(1)
    s.add(P.Layer(inner, time=P.stops({0: 0, go.end: 3})), P.ValueTracker(X.ago(P.stops({go.start: 0, go.end: 2}), .5), key="late"))
    s.wait(1)
    s.play(go)
    s.wait(1)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in (0, 20, 45, 70, 89):
        points = film.points("inner", f)
        assert (points[:, 0].min() + points[:, 0].max()) / 2 == pytest.approx(at(P.stops({0: 0, 2: 3}), f / FPS), abs=1e-7)
        assert film.prop("late", "value", f)[0] == pytest.approx(at(P.stops({1: 0, 2: 2}), max(f / FPS - .5, 0)), abs=1e-7)
