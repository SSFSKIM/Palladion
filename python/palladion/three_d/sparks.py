"""`Sparks`: hot chips that a wheel, a welder or a blow throws, as points of light in space (`core.Lines`, its dots).

**One table, by formulas of the row.** A row is one spark after another: each `turn` seconds a new one is born in it, thrown by
lot anew, when the one before it has been out for `_REST` seconds. That is longer than a shutter is open, so no picture sees two
of them in one row, and nothing is smeared from where one went out to where the next is born. Where a spark is at a time follows
from the row, the time and the seed alone; nothing is stepped and nothing kept.

**Its way.** The air slows a spark by as much as it is fast, so its way is known at every age: from the speed `v` it has gone
`v * s(t)` after `t` seconds, `s(t) = (1 - exp(-k t)) / k`, and fallen `g * (t - s(t)) / k`; without air those are `v t` and
`g t^2 / 2`, and `_flight` has both by one form. When it meets the floor has no closed form and is found by Newton's steps; what
comes after is the same way again, from there, with less speed.

**A spark that bursts** has some rows more, each for one of the bits that it leaves: each knows of itself where its spark went out.

**Its light** goes with its colour: at the share `x` of its life it is `color ** (.35 + 1.5 x)`, a pale tone of the colour as it
is born and a deep one as it goes out, and as much darker as hot iron is that cools. It is light as light is: the engine smears a
spark along its way while the shutter is open, and the longer the smear, the fainter each place of it.

**How much light there is at a time** (`Sparks.flicker`) follows from the same rows, without where they are: the build adds up what each
burns in every part of a frame (`spark_light.py`), and the film reads one number."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import Lines, Table, Tracker
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import is_live
from palladion.mobject.handle import Mobject
from palladion.mobject.values import as_point, fold, is_expr
from palladion.theme import constants as C
from palladion.theme.colors import WHITE, LiveColor, srgb_to_linear

from .air import _strength
from .coloring import SpaceHandle

GRAVITY = 9.81  # metres a second, each second
COLOR = "#ffa040"
MADE = [False]  # whether this process has made any: until then nothing is searched for them (`settle`, `written`)

_REST = .1  # seconds that a row is empty for between two sparks: more than a shutter is open, at 10 frames a second too
_AT_ONCE = .02  # seconds that a blow takes, of which nobody says how long
_LIGHT = 700.0  # how bright a spark is as it is born, times white paper in full light
_COOLS = 3.6  # by how many powers of e it is darker as it goes out
_SLOWED = 5.0, .6  # the share of its speed that the air takes each second, of the smallest and of the largest
_ALWAYS = 1e6  # seconds: longer than any film
_NEVER = 1e3  # seconds: longer than any spark lives
_JUST = .01  # seconds before and after a spark's birth between which its place says how fast that goes
_LEVEL = 1e-5  # metres a second: what goes down no faster than this goes level
_MOST = 1 << 18  # rows
_BITS = 5  # into which one bursts
_BIT_LASTS, _BIT_SPEED, _BIT_SLOWED, _BIT_WIDTH = (.02, .06), (1.2, 5.0), 18.0, .6
_BURSTS_AT = .55  # how far one has cooled when it bursts, of its whole way


def _refuse(message: str, fix: str | None = None, site=None):
    raise DiagnosticError("SOLID_INVALID", message, *(site or call_site())[:2], fix=fix)


def _number(value, name: str, says: str, least: float = 0.0, most: float = math.inf, above: bool = False) -> float:
    v = fold(value)
    if is_expr(v):
        _refuse(f"Sparks({name}=...) follows a value: it is one number for all of them, {says}", "Where they fly from, at=, which way, "
                "direction=, and how many, rate=, may follow one.")
    if isinstance(v, bool) or not isinstance(v, (int, float, np.number)) or not (least < v if above else least <= v) or not v <= most:
        _refuse(f"Sparks({name}={value!r}): {says}")
    return float(v)


def _range(value, name: str, says: str, least: float = 0.0) -> tuple[float, float]:
    """The smallest and the largest of what differs from spark to spark; one number, and all are alike."""
    pair = tuple(value) if isinstance(value, (tuple, list, np.ndarray)) else (value, value)
    if len(pair) != 2:
        _refuse(f"Sparks({name}={value!r}): {says}")
    low, high = (_number(v, name, says, least, above=True) for v in pair)
    if low > high:
        _refuse(f"Sparks({name}={value!r}): {says}, the smaller first")
    return low, high


class _Gate(Tracker):
    """The seconds since the first spark may be born, and those since the last. Where nobody says when the first is, the object's coming
    on the scene does (`comes`), which the compile knows (`settle`); of a blow (`blow`) the last is `_AT_ONCE` later unless said."""

    takes_over = False
    comes = blow = False
    said = None  # the author's line, where `ends=` is said and only the compile knows whether that is after the first (`written`)


@dataclass(frozen=True)
class _Kind:
    """What each spark of a table is drawn by lot from; `turn`: the seconds from one of a row to its next, None for a blow."""

    seed: int
    lasts: tuple
    size: tuple
    turn: float | None

    def of(self, lot) -> tuple:
        """How large one is, from 0 to 1, and how long it lives, by its lots, `lot(k)`: numbers, arrays or a row's."""
        big = lot(0) ** 2.2  # many are small
        return big, _between(*self.lasts, .7 * big + .3 * lot(1))

    def width(self, big):
        return _between(*self.size, big)


class _Flicker(Tracker):
    """How much light the sparks give, 1 for as much as a steady stream of them does, and beside it the share of the most that are born.
    What it is, is known once the timeline is (`written`), and worked out where somebody `asked` for it."""

    takes_over = asked = False
    kind: _Kind


class Sparks(SpaceHandle):
    """Sparks that fly from the point `at`: of a grindstone, a welder, a blow of steel on steel, a sparkler.

        wheel = P.Sparks((0, 0, 1), P.RIGHT, floor=0)
        torch = P.Sparks(tip, P.OUT, spread=60*P.DEGREES, speed=(1, 5), rate=500)          # `tip` may move
        blow  = P.Sparks((0, 0, 1), P.OUT, spread=80*P.DEGREES, count=150, begins=hit.end)
        stick = P.Sparks(end, spread=P.PI, speed=(1, 5), lasts=(.05, .3), rate=1500, bursts=.6)      # to all sides

    Lengths are metres and times seconds. `direction` is the way they go, and `spread` how far to the side of it nearly all of them
    stay. Each is another: many are small, slow down soon and are out in a moment, few are large and go far. `speed`, `lasts` and
    `size`, how wide a spark is, take the smallest and the largest, `speed=(2, 8)`. `falls` is how heavy they are and `air` how much
    the air slows them, 1 as on earth and 0 not at all. `floor` is the height at which they bounce, or a thing on whose top they
    do: they lose most of their speed there and scatter. With no floor they fall on, out of sight where a solid hides them.

    They are light: pale and bright as they are born, then more and more in their `color`, darker and redder until they are out.
    `strength=2` is twice as bright. What is brighter than white blooms where the camera has a `bloom`. They light nothing, throw no
    shadow and hide nothing: a `P.Lamp` stands beside them for the light on the floor. **The engine blurs what moves**, so never
    draw a streak: a spark is a point, and as long in the picture as it goes while the shutter is open.

    `flicker` is how much of their light burns at a time, for that lamp: `P.Lamp(at, size=(.1, .1), strength=2*sparks.flicker)`
    goes up and down as they do. 1 is what a stream of so many gives on average, and one whose `rate` follows a value gives less as that
    does, 1 at `most`. Of a blow 1 is its brightest moment, from which it dies away. It is 0 while there are none.

    `bursts` is the share of them that end in a small star, as those of steel with much carbon in it do and most of a sparkler's: 0 for
    stainless steel, a welder, a fire.

    `rate` is how many are born a second, 1,000 unless said. It may follow a value, `rate=600*pressed.value`, with `most=600` the
    most that this ever is. Or `count` says how many a blow throws, all at once. `begins` and `ends` say when the first and the last
    are born: a moment of the script (`hit.end`, a word of the narration) or seconds. Those in the air fly on. What is on the scene
    from its start and has no `begins` has been going on before it; what comes on later begins then.

    `at` and `direction` may follow a value or a thing: each spark keeps the place and the way that it was born with, and takes along
    the speed that `at` had then, as from a grinder in a hand or a sparkler that is swung. The whole moves, turns, grows and fades as
    one thing, and falls and bounces by its own axes. The same `seed` throws the same sparks."""

    def __init__(self, at=C.ORIGIN, direction=C.OUT, *, spread=16 * C.DEGREES, speed=(4, 14), rate=None, count=None, lasts=(.15, 1.3), color=COLOR,
                 strength=1, size=(.0008, .004), falls=1, air=1, floor=None, bursts=.15, begins=None, ends=None, most=None, seed: int = 1, opacity=None,
                 key: str | None = None):
        from .emission import give

        slow, fast = _range(speed, "speed", "how fast the slowest and the fastest are, metres a second")
        self._short, self._long = _range(lasts, "lasts", "how many seconds the shortest and the longest live")
        wide = _range(size, "size", "how wide the smallest and the largest are, in metres")
        self._slow, self._fast = slow, fast
        self._g = GRAVITY * _number(falls, "falls", "how heavy they are, from 0, not at all, to 1, as on earth, and more")
        self._air = _number(air, "air", "how much the air slows them, from 0, not at all, to 1, and more")
        self._spread = _number(spread, "spread", "an angle from the direction, up to P.PI, to all sides", most=math.pi + 1e-9)
        if isinstance(seed, bool) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 1 << 32:
            _refuse(f"Sparks(seed={seed!r}): a whole number of at least 0; each throws others")
        self._seed = int(seed)
        self._floor = _height(floor)
        self._place, self._way = _place(at), _way(direction)
        self._bits = _number(bursts, "bursts", "the share of them that burst as they end, from 0 to 1", most=1) > 0
        many, turn, share = self._many(rate, count, most)
        lot = np.random.default_rng(self._seed)
        phase, burst = (np.arange(many) + lot.random(many)) / many, lot.random(many) < bursts
        of = np.concatenate([np.arange(many), np.repeat(np.flatnonzero(burst), _BITS)])
        table = self._table = Table(len(of), type_name="Sparks")
        table.constant("spark", of)
        table.constant("phase", phase[of] * (1.0 if turn is None else turn))
        if self._bits:
            table.constant("bit", np.arange(len(of)) >= many)
            table.constant("bursts", burst[of])
        self._gate, self._clock = _Gate(type_name="SparksGate"), Tracker(type_name="SparksClock")
        self._clock.takes_over, self._burning = False, _Flicker(type_name="SparksFlicker")
        self._kind = self._burning.kind = _Kind(self._seed, (self._short, self._long), wide, turn)
        self._burning.value = 1.0, 1.0 if share is None else share
        node = Lines(table, self._gate, self._clock, self._burning, place="place", width="width", color="light", shown="shown", dots=True,
                     width_in="space", covers=False, key=key, type_name=type(self).__name__)
        Mobject.__init__(self, node)
        MADE[0] = True
        self._node_when(begins, ends, turn)
        node.stroke_width = 1.0  # times the width of each
        give(node, "Sparks", emission=WHITE, emission_strength=_strength(strength, "Sparks"))
        self._set_paint("stroke_color", COLOR if color is None else color)
        if opacity is not None:
            node.opacity = opacity
        self._formulas(turn, share)
        self._said = dict(at=at, direction=direction, spread=spread, speed=speed, rate=rate, count=count, lasts=lasts, size=size, falls=falls,
                          air=air, floor=floor, bursts=bursts, begins=begins, ends=ends, most=most, seed=seed)

    # -- how many, and when --------------------------------------------------------------------------------------------------------
    def _many(self, rate, count, most) -> tuple:
        """How many rows there are for sparks, the seconds from one spark of a row to its next, None where each is one spark, and the
        share of the most that are born which there is at a time, None where it is all of them."""
        if count is not None:
            if rate is not None or most is not None:
                _refuse("Sparks(count=..., rate=...): count= is how many a blow throws in all, rate= how many are born a second", "Give one.")
            if isinstance(count, bool) or not isinstance(count, (int, np.integer)) or not 1 <= count <= _MOST:
                _refuse(f"Sparks(count={count!r}): how many a blow throws, a whole number from 1 to {_MOST}")
            return int(count), None, None
        said, share = fold(1000 if rate is None else rate), None
        if is_expr(said):
            if most is None:
                _refuse("Sparks(rate=...) follows a value, and how many there may be at once has to be known", "Say the most that it ever is, "
                        "`rate=600*pressed.value, most=600`.")
            top = _number(most, "most", "the most that are ever born a second", above=True)
            share = said / top
        elif most is not None:
            _refuse(f"Sparks(rate={rate!r}, most=...): most= is for a rate that follows a value", "Leave it out.")
        else:
            top = _number(said, "rate", "how many are born a second, a number above 0, or one that follows a value", above=True)
        rows = math.ceil(top * (self._long + _REST + (_BIT_LASTS[1] if self._bits else 0.0))) + 1
        if rows > _MOST:
            _refuse(f"Sparks: {top:g} a second that live up to {self._long:g} s are {rows:,} at once, and at most {_MOST:,} can be",
                    "Fewer of them, or shorter lives.")
        return rows, rows / top, share

    def _node_when(self, begins, ends, turn) -> None:
        """What the rows read of the time, in numbers small enough for a graphics card: where in its turn the table is, and how many there
        have been, one more, so that those before the scene's start have a number too; and the seconds since the first and the last."""
        gate, since, until = self._gate, _since(begins, "begins"), _since(ends, "ends")
        gate.blow = turn is None
        if until is not None:
            if _known(begins) and _known(ends):
                _in_order(float(begins), float(ends), gate.blow)
            else:
                gate.said = call_site()
        if turn is not None:
            turns = X.floor(X.time() / turn)
            self._clock.value = X.time() - turn * turns, turns + 1
        if since is None:
            gate.comes = True
            since = X.time() if gate.blow else _ALWAYS
        if until is None:
            until = since - _AT_ONCE if gate.blow else -_ALWAYS
        gate.value = since, until

    # -- what each row says ----------------------------------------------------------------------------------------------------------
    def _formulas(self, turn, share) -> None:
        t, cell = self._table, self._table.cell
        since, until = (self._gate.read("value", k) for k in range(2))
        if turn is None:
            age, turns = since - cell("phase") * (since - until), X.const(0.0)
        else:
            into = self._clock.read("value", 0) - cell("phase")
            late = into < 0  # it is in the turn before
            age, turns = X.where(late, into + turn, into), self._clock.read("value", 1) - X.where(late, 1.0, 0.0)
        big, life = self._kind.of(lambda k: X.random(self._seed, cell("spark"), turns, k))
        t.formula("born", (age, turns, life, big))

        age, turns, life, big = (cell("born", k) for k in range(4))
        chance = lambda k: X.random(self._seed, cell("spark"), turns, k)  # noqa: E731
        fast = self._slow + (self._fast - self._slow) * (.35 * big + .65 * chance(2))
        way = [fast * c for c in self._ways(age, chance(3), chance(4))]
        if (along := self._goes_along(age)) is not None:
            way = [a + b for a, b in zip(way, along, strict=True)]
        t.formula("thrown", (*way, self._air * _between(*_SLOWED, big)))
        thrown, k = [cell("thrown", j) for j in range(3)], cell("thrown", 3)

        born = X.logical_and(age >= 0, age <= since)
        if turn is not None:
            born = X.logical_and(born, age > until)
            if share is not None:
                born = X.logical_and(born, chance(5) < X.ago(share, age))
        width, x = self._kind.width(big), X.clip(age / life, 0.0, 1.0)
        light = _glows(x, 1.0 - x ** 6)
        if not self._bits:
            place, there = self._path(age, thrown, k, chance)[0], age < life
        else:
            bit, own = cell("bit") > .5, lambda k: X.random(self._seed, Table.row(), turns, 40 + k)  # noqa: E731
            since_burst, lasts = age - life, _between(*_BIT_LASTS, own(0))
            at, v = self._path(X.minimum(age, life), thrown, k, chance)
            c, round_, fast = 2 * own(1) - 1, math.tau * own(2), _between(*_BIT_SPEED, own(3))
            s = X.sqrt(X.maximum(1.0 - c * c, 0.0))
            goes = _flight(X.maximum(since_burst, 0.0), _BIT_SLOWED)[1] * X.where(bit, 1.0, 0.0)
            place = [p + goes * (.4 * a + fast * b) for p, a, b in zip(at, v, (s * X.cos(round_), s * X.sin(round_), c))]
            if self._floor is not None:
                place[2] = X.maximum(place[2], self._floor)
            y = X.clip(since_burst / lasts, 0.0, 1.0)
            there = X.where(bit, X.logical_and(since_burst >= 0, since_burst < lasts), age < life)
            x = X.where(bit, _BURSTS_AT * y, X.where(cell("bursts") > .5, _BURSTS_AT * x, x))
            light = _glows(x, X.where(bit, 1.0 - y * y, 1.0 - x ** 6))
            width = width * X.where(bit, _BIT_WIDTH, 1.0)
        t.formula("shown", X.where(X.logical_and(born, there), 1.0, 0.0))
        t.formula("place", tuple(place), "place")
        color = srgb_to_linear(LiveColor(self.node.read("stroke_color", j) for j in range(3)))
        t.formula("light", tuple(light * c for c in _tones(color, x)), "light")
        t.formula("width", width * _shrunk(x))

    def _goes_along(self, age) -> list | None:
        """The speed that the place had as the spark left it, None where it stands still. What jumps there, from one place to another
        between two moments, throws nothing: of the way just before and the way just after the shorter counts."""
        if not any(map(is_expr, map(fold, self._place))):
            return None
        before, then, after = (_then(self._place, age + d) for d in (_JUST, 0.0, -_JUST))
        came, goes = ([(b - a) / _JUST for a, b in zip(*way, strict=True)] for way in ((before, then), (then, after)))
        slower = sum(a * a for a in came) <= sum(b * b for b in goes)
        return [X.where(slower, a, b) for a, b in zip(came, goes, strict=True)]

    def _ways(self, age, far, round_) -> list:
        """Which way it is thrown, one long, by two lots: `far` from the direction, which it was then, and `round_` it. Denser near the
        middle, as a normal distribution is of which 19 in 20 lie within the spread; to all sides it is even."""
        reach = 1 - math.cos(self._spread)
        near = 3 * min((math.pi - self._spread) / (math.pi / 2), 1.0)
        most = min(2.0, 2 / reach) if reach > 0 else 0.0
        if near > 1e-3:
            far = X.log(1.0 - far * (1 - math.exp(-near * most))) * (-1 / near)
        c = X.clip(1.0 - reach * far, -1.0, 1.0)
        s = X.sqrt(X.maximum(1.0 - c * c, 0.0))
        a, b, d = _frame(_then(self._way, age))
        u, v = s * X.cos(math.tau * round_), s * X.sin(math.tau * round_)
        return [c * d[j] + u * a[j] + v * b[j] for j in range(3)]

    def _path(self, age, v, k, chance) -> tuple:
        """Where it is at an age, and how fast it goes there: one flight after another, each until it meets the floor."""
        t, g = self._table, self._g
        at = _then(self._place, t.cell("born"))
        z = at[2] if self._floor is None else X.maximum(at[2] - self._floor, 0.0)
        places, left, goes = [at[0], at[1]], age, None
        for name in (None,) if self._floor is None else ("first bounce", "second bounce", None):
            here = left
            if name is not None:
                first = goes is None
                hits = self._lands(z if first else 0.0, v[2], k)
                t.formula(name, (hits, *self._thrown_back(v, k, hits, lambda j, first=first: chance((6 if first else 11) + j))))
                here = X.minimum(left, t.cell(name))
            e, s, fallen = _flight(here, k)
            places = [p + v[j] * s for j, p in enumerate(places)]
            z = z + v[2] * s - g * fallen
            now = v[0] * e, v[1] * e, v[2] * e - g * s
            goes = now if goes is None else [X.where(left > 0, a, b) for a, b in zip(now, goes)]
            if name is not None:
                left, v = X.maximum(left - t.cell(name), 0.0), [t.cell(name, 1 + j) for j in range(3)]
        return [*places, z if self._floor is None else self._floor + X.maximum(z, 0.0)], goes  # at last it rolls on, until it is out

    def _lands(self, high, up, k):
        """The seconds until a spark so high over the floor that goes up at `up` meets it. From when it would without air, Newton's steps
        come nearer from one side, since its way bends to one side alone. What nothing pulls down lands only if it was thrown down, and
        far enough for the air."""
        g = self._g
        if not g:
            s = high / X.maximum(-up, _LEVEL)  # so long without air
            y = k * s  # of the way that it goes before the air has stopped it, this share
            t = s * X.where(y < .1, 1.0 + y * (1 / 2 + y * (1 / 3 + y * (1 / 4 + y * (1 / 5 + y / 6)))),
                            -X.log(X.maximum(1.0 - y, 1e-6)) / X.maximum(y, .1))
            return X.where(X.logical_and(up < -_LEVEL, y < 1), X.minimum(t, _NEVER), _NEVER)
        fall = X.sqrt(up * up + 2 * g * high)
        t = X.minimum(X.where(up > 0, (up + fall) / g, 2 * high / X.maximum(fall - up, 1e-6)), _NEVER)
        for _ in range(4):
            e, s, fallen = _flight(t, k)
            t = X.clip(t - (high + up * s - g * fallen) / X.minimum(up * e - g * s, -1e-4), 0.0, _NEVER)
        return t

    def _thrown_back(self, v, k, t, chance) -> tuple:
        """The speed that is left to a spark that meets the floor after `t` seconds: at most nine tenths of what it had, some of it to
        the side."""
        e, s, _ = _flight(t, k)
        x, y, down = v[0] * e, v[1] * e, X.maximum(self._g * s - v[2] * e, 0.0)
        hard = X.sqrt(x * x + y * y + down * down)
        along, turn, off = .4 + .3 * chance(0), math.tau * chance(1), .18 * hard * X.sqrt(chance(2))
        return x * along + off * X.cos(turn), y * along + off * X.sin(turn), down * (.25 + .35 * chance(3)) + .08 * hard * chance(4)

    # -- as an object ------------------------------------------------------------------------------------------------------------------
    def _has_own_points(self) -> bool:
        return False  # in no box: they are all over the place

    def _points(self) -> np.ndarray:
        return np.zeros((0, 3))

    def _middle(self) -> tuple:
        """Where a label's leader ends: where they fly from."""
        return tuple(map(fold, self._place))

    @property
    def flicker(self):
        """How much of their light burns at a time, a value for the lamp beside them: 1 for what a stream of so many gives on
        average, or for a blow's brightest moment. Their own `strength` and a fade are not in it."""
        n = self._burning
        if not n.asked:
            n.asked, n.value = True, (X.where(X.time() < 0, 0.0, 1.0), n.base("value")[1])  # one that changes, until it is known
        return n.read("value", 0)

    @property
    def strength(self):
        """How bright they are: 1 as they are made, 0 not at all. It is animated as a place is: `sparks.animate.set(strength=2)`."""
        return self._get_light()[1]

    @strength.setter
    def strength(self, value) -> None:
        self._shines(emission_strength=_strength(value, "Sparks"))

    def _refuse_of_a_line(self, name: str, value) -> None:
        if name != "stroke_color":
            super()._refuse_of_a_line(name, value)


def _held(name: str) -> property:
    """A word of the constructor: it is read, and set there alone."""
    def said(self):
        return self._said[name]

    def refuse(self, value):
        _refuse(f"Sparks.{name} is said where they are made and holds for the whole film", {
            "rate": "Let the rate follow a value there, `P.Sparks(rate=600*pressed.value, most=600)`, and animate that.",
            "at": "Let the place follow a value or a thing there, `P.Sparks(tip)`, and move that; `sparks.shift(...)` moves the whole with all that is "
                  "in the air.",
            "direction": "Let the direction follow a value there, and animate that."}.get(
                name, f"Say `P.Sparks({name}=...)`; other sparks beside these may differ from them."))

    return property(said, refuse, doc=f"`{name}=` as it was said where they were made.")


for _name in ("at", "direction", "spread", "speed", "rate", "count", "lasts", "size", "falls", "air", "floor", "bursts", "begins", "ends", "most", "seed"):
    setattr(Sparks, _name, _held(_name))


def _height(floor) -> float | None:
    if floor is None:
        return None
    if isinstance(floor, Mobject):
        got = fold(floor.get_critical_point(C.OUT)[2])
        if is_expr(got):
            _refuse(f"Sparks(floor={floor!r}): it moves by a value, and the floor stands still", "Give the height itself, floor=0.")
        return float(got)
    return _number(floor, "floor", "the height at which they bounce, a number, or a thing on whose top they do", least=-math.inf)


def _place(at):
    return as_point(at.live.get_center() if isinstance(at, Mobject) else at, "Sparks(at=...)")


def _way(direction):
    if isinstance(direction, Mobject):
        _refuse(f"Sparks(direction={direction!r}): the way they go, a vector", "From the place to a thing it is thing.get_center() - place.")
    d = as_point(direction, "Sparks(direction=...)")
    if not is_live(*d) and not np.linalg.norm(d.astype(float)):
        _refuse(f"Sparks(direction={direction!r}) has no direction: its length is 0", "To all sides is spread=P.PI, with any direction.")
    return d


def _since(moment, name: str):
    """The seconds since a moment of the script, or None."""
    if moment is None:
        return None
    try:
        return X.lift(X.time(since=moment))
    except TypeError:
        _refuse(f"Sparks({name}={moment!r}): a moment of the script, an action's .start or .end or a word of the narration, or seconds from "
                "the scene's start")


def _known(moment) -> bool:
    return isinstance(moment, (int, float))


def _in_order(begins: float, ends: float, blow: bool, comes: bool = False, site=None) -> None:
    """Refuses a last spark before the first, of which there would be none. A blow may throw all of them in one instant."""
    if ends > begins + (-1e-6 if blow else 1e-6):
        return
    first, fix = f"at {begins:.4g} s", "Say a moment for ends= that is after the first, or leave it out"
    if comes:
        first, fix = f"when they come on the scene, {first}", f"{fix}, or say with begins= when they begin"
    _refuse(f"Sparks(ends=...): the last is born at {ends:.4g} s and the first {first}, so there are none", f"{fix}.", site)


def _then(v, age) -> list:
    """`v` as it was when the spark was born."""
    return [X.ago(c, age) if is_expr(c) else float(c) for c in map(fold, v)]


def _frame(d) -> tuple:
    """`d` one long, and two ways across it."""
    if is_live(*d):
        by = 1.0 / X.maximum(X.sqrt(sum(X.lift(c) * c for c in d)), 1e-9)
        x, y, z = (X.lift(c) * by for c in d)
        up = X.where(z >= 0, 1.0, -1.0)
        a = -1.0 / (up + z)
        return (1.0 + up * x * x * a, up * x * y * a, -up * x), (x * y * a, up + y * y * a, -y), (x, y, z)
    d = np.array(d, float) / np.linalg.norm(np.array(d, float))
    a = np.cross(np.eye(3)[np.argmin(np.abs(d))], d)
    a /= np.linalg.norm(a)
    return tuple(tuple(map(float, v)) for v in (a, np.cross(d, a), d))


def _between(low: float, high: float, share):
    """From one number to another by equal factors."""
    return low * np.exp(math.log(high / low) * share)


# What one looks like that has cooled by the share `x`: of numbers for all of a table at once, and of a row's own.
def _glows(x, left):
    """How bright it is, `left` of what it would be as it goes out."""
    return _LIGHT * np.exp(-_COOLS * x ** 1.6) * left


def _tones(color, x) -> list:
    """The three colours of its light: a pale tone of its colour at first, a deep one at last."""
    top = np.maximum(np.maximum(np.maximum(color[0], color[1]), color[2]), 1e-6)
    return [np.exp((.35 + 1.5 * x) * np.log(np.maximum(c / top, 1e-3))) for c in color]


def _shrunk(x):
    return 1.0 - .3 * x


def _flight(t, k) -> tuple:
    """Of `t` seconds in which the air slows it by the share `k` a second: the share of its speed that is left, how far a speed of 1 has
    gone, and how far a pull of 1 has had it fall. For little air by a series: there it is a difference of numbers almost the same."""
    x = k * t
    most = X.maximum(x, .5)
    near = 1 / 2 - x * (1 / 6 - x * (1 / 24 - x * (1 / 120 - x * (1 / 720 - x * (1 / 5040 - x / 40320)))))
    bent = X.where(x < .5, near, (most - 1.0 + X.exp(-most)) / (most * most))  # (x - 1 + exp(-x)) / x^2
    return X.exp(-x), t * (1.0 - x * bent), t * t * bent


def _nodes(compiler):
    stack = [compiler.core.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        yield n


def shown(compiler, node) -> tuple[list, int]:
    """From which frame to which `node` is on the scene, and how many frames there are."""
    from palladion.core.reach import interval_frames
    from palladion.flow.settle import _shown

    if compiler.core.timeline is None:
        return [(0, math.inf)], 1
    frames, length = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
    return _shown(node, frames), length


def settle(compiler) -> None:
    """Has those that begin as they come on the scene begin then, once presence is written."""
    if not MADE[0]:
        return
    there = compiler.__dict__["_sparks_there"] = set()  # what is on the scene, before what is only read is put there too
    for n in _nodes(compiler):
        if isinstance(n, _Flicker):
            there.add(id(n))
        if isinstance(n, _Gate) and n.comes and (spans := shown(compiler, n.parent)[0]) and (first := spans[0][0]) > 0:
            since = X.time() - first * compiler.core.frame / FLICKS_PER_SECOND
            n.value = since, since - _AT_ONCE if n.blow and n.said is None else n.base("value")[1]


def written(compiler) -> None:
    """Once every moment of the script is written out as seconds: refuses those that end before they begin, and works out how much
    light there is at each time where that is asked for."""
    if not MADE[0]:
        return
    for n in list(_nodes(compiler)):
        if isinstance(n, _Gate) and n.said is not None:
            _in_order(*_from_to(n), n.blow, n.comes, n.said)
        if isinstance(n, _Flicker):
            if n.asked and id(n) not in compiler.__dict__["_sparks_there"]:
                _refuse("Sparks.flicker is read, and those sparks are never on the scene", "Add them, `scene.add(sparks)`; there they may be "
                        "out of the picture.", n.site)
            from .spark_light import flicker

            n.value = flicker(compiler, n) if n.asked else 1.0, 0.0


def _from_to(gate) -> tuple:
    """When the first and the last are born, in seconds: far from any film's where there is no first or no last."""
    begins, ends = (-fold(e) for e in X.replace_leaves(gate.base("value"), lambda x: 0.0 if x.op == X.Op.Time else None))
    return begins, ends


__all__ = ["Sparks"]
