"""`StreamLines`: the ways that points carried by a plane field go (C3; Manim's class of that name).

The field is asked once, where the scene is built, and each line is an ordinary path from then on. A line's pieces take equal
times, so half of its curves are half of its time: a sliver that goes along it evenly goes as fast as the field says, and the flow
is that, a function of the scene's time.

Differences from Manim 0.20.1, named. A step along the field is of the fourth order, where Manim's straight steps carry a point that
goes round in a circle out of it. Every line flows at the field's speed and begins again when it has passed; Manim gives a line that
left the picture early the time of a whole one. A line's colours are a gradient fitted to the field's along it. Colours and
their range are said as `VectorField` says them."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.animation._base import ManimAnimation
from palladion.compat import idioms
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VMobject, as_point, at_line
from palladion.paint import LinearGradient
from palladion.tex.matrix import KeyedGroup
from palladion.theme.colors import color as parse_color
from palladion.timeline.animation import Change

from ._values import varies

_TURN = .6  # how much of a speed changes in one step at most: where it changes more the steps are smaller
_FINEST = 256  # how many times smaller at most
_CLOSE = .003  # how near a line's curves lie to the way that was found
_ONE_COLOR = .02  # of the colours' range: what a line has less of is one colour


class StreamLines(KeyedGroup):
    """The ways that points carried by a plane field go, and the flow along them.

        lines = P.StreamLines(lambda p: P.RIGHT * np.sin(p[1]) + P.UP * np.cos(p[0]), virtual_time=2)
        scene.add(lines)
        lines.start_animation(flow_speed=1.5)                 # it flows from this line on
        scene.wait(4)
        scene.play(lines.end_animation())                     # and ends with the lines whole
        scene.play(lines.create())                            # or: draws them, one after another

    `func` takes a point `(x, y, 0)` and gives the speed there, two or three components, z being 0. A point starts near each place of the
    grid `x_range` by `y_range`, `(start, end)` or `(start, end, step)`, `n_repeats` of them, up to half of `noise_factor` off it, and goes on for
    `virtual_time` seconds or until it is `padding` outside the grid. `dt` is the time between the places at which the field is asked.

    Colours go by the field's magnitude over `magnitude_range` as in `VectorField`, or by `color_scheme(vector)`; `color=` is one ink.
    `lines.stream_lines` are the lines: each may be styled and moved. The field can't follow a value: `VectorField` does."""

    def __init__(self, func, color=None, *, color_scheme=None, colors=("#408cd4", "#ffce70"), magnitude_range=(0., 2.),
                 x_range=(-8, 8, .5), y_range=(-4, 4, .5), noise_factor: float | None = None, n_repeats: int = 1,
                 dt: float = .05, virtual_time: float = 3, max_anchors_per_line: int = 100, padding: float = 3,
                 stroke_width: float = 1, opacity: float = 1, key: str | None = None, **manim):
        for name in manim:
            raise TypeError(f"StreamLines takes no {name}=" + (f": {_ONCE[name]}" if name in _ONCE else ""))
        super().__init__(key=key)
        from .field import _samples

        x_range, y_range = ((*r, .5) if len(r) == 2 else tuple(r) for r in (x_range, y_range))
        xs, ys, _ = _samples(x_range, y_range)
        self.func, self.virtual_time = func, float(virtual_time)
        if not (dt > 0 and virtual_time > 0 and max_anchors_per_line > 1):
            raise ValueError("StreamLines: dt and virtual_time are more than 0, and a line has two anchors at least")
        colors = tuple(map(parse_color, (color,) if color is not None else colors))
        low, high = map(float, magnitude_range)
        if not colors or not low < high:
            raise ValueError("StreamLines needs a colour at least, and a magnitude_range that rises")
        noise = y_range[2] / 2 if noise_factor is None else noise_factor
        places = np.array([(x, y) for _ in range(n_repeats) for x in xs for y in ys], dtype=float)
        starts = places + noise * (np.random.default_rng(0).random(places.shape) - .5)
        box = xs[0] - padding, xs[-1] + padding, ys[0] - padding, ys[-1] + padding
        self._times: list[float] = []  # how long a point takes along each line, in seconds of the field
        for i, line, time in sorted(_lines(_Field(func), starts, 2 * dt, math.ceil(virtual_time / (2 * dt)), box, max_anchors_per_line - 1),
                                    key=lambda found: found[0]):
            curves, places, speeds = line
            values = np.hypot(*speeds.T) if color_scheme is None else np.array(
                [float(color_scheme(np.array([u, v, 0.0]))) for u, v in speeds])
            line = VMobject(stroke_width=stroke_width, stroke_opacity=opacity, key=self.child_key(f"line.{i}"))
            line.set_anchors_and_handles(*curves)
            line.set_stroke(color=_paint(places, (values - low) / (high - low), colors))
            self._times.append(time)
            self.add(line)
        if not self._times:
            raise ValueError("StreamLines: the field is 0 at every place of the grid, so nothing moves")
        self._flow = None

    @property
    def stream_lines(self) -> list:
        """The lines."""
        return list(self._submobjects)

    # -- drawing them ---------------------------------------------------------------------------
    def create(self, lag_ratio: float | None = None, run_time: float | None = None, **kwargs):
        """An animation that draws the lines, in no order of their places, each in `run_time` seconds, `virtual_time` where it isn't
        given. All of them take half as long again, or as `lag_ratio` says."""
        from palladion.animation.creation import Create
        from palladion.timeline.composition import AnimationGroup

        lines = self.stream_lines
        run_time = self.virtual_time if run_time is None else run_time
        plays = [Create(lines[i], run_time=run_time, **kwargs) for i in np.random.default_rng(1).permutation(len(lines))]
        return AnimationGroup(*plays, lag_ratio=.5 / len(lines) if lag_ratio is None else lag_ratio)

    # -- the flow -------------------------------------------------------------------------------
    def start_animation(self, warm_up: bool = True, flow_speed: float = 1, time_width: float = 0.3, rate_func=None, **manim):
        """Has the lines flow from this line of the script on: a sliver `time_width` of a line goes along each, again and again, at
        `flow_speed` times the field's speed. `warm_up`: they begin one after another; else all of them flow already."""
        for name in manim:
            raise TypeError(f"start_animation takes no {name}=" + (f": {_ONCE[name]}" if name in _ONCE else ""))
        if not (flow_speed > 0 and time_width > 0):
            raise ValueError("start_animation: flow_speed and time_width are more than 0")
        state = at_line.script()
        since = None if state is None or not state.plays else state._scene()._plays[-1].end
        how = since, warm_up, flow_speed, time_width, rate_func
        if not at_line.plays(self, lambda: at_line._followed(self, "_flows", how, {}, False)):
            self._flows(*how)
        self._flow = how
        return self

    def _flows(self, *how) -> None:
        self._flow = how  # of the copy too, by which a script knows it after the line
        width = how[3]
        for line, along in zip(self._submobjects, self._along(*how), strict=True):
            along = along(_clock(how[0]))
            line.node.trim_start, line.node.trim_end = X.maximum(along - width, 0.0), X.minimum(along, 1.0)

    def _along(self, _, warm_up: bool, speed: float, width: float, rate) -> list:
        """For each line, how far its sliver has come at a moment of the flow, in lengths of the line, of which it goes `1 + width`."""
        def of(time: float, begins: float):
            def along(now):
                turns = now * (speed / (time * (1 + width))) + (-begins if warm_up else begins)
                share = turns - X.floor(turns)
                share = (share if rate is None else rate(share)) * (1 + width)
                return X.where(turns < 0, 0.0, share) if warm_up else share
            return along

        return [of(*x) for x in zip(self._times, np.random.default_rng(2).random(len(self._times)).tolist(), strict=True)]

    def end_animation(self, **kwargs):
        """An animation that ends the flow: each sliver goes on to the end of its line, and then the line is drawn, as fast as the flow
        went and slower towards its end."""
        if self._flow is None:
            raise ValueError("end_animation() ends a flow, and start_animation() has not begun one")
        how, self._flow = self._flow, None
        return _FlowEnds(self, how, **kwargs)

    def __repr__(self) -> str:
        return f"StreamLines({len(self._submobjects)} lines)"

    create.plain_read = start_animation.plain_read = end_animation.plain_read = True  # what each does it does by itself


_ONCE = {
    "min_color_scheme_value": "write magnitude_range=(low, high)", "max_color_scheme_value": "write magnitude_range=(low, high)",
    "three_dimensions": "its lines lie in the plane; of a field in space, find the ways yourself and draw a path along each",
    "z_range": "its lines lie in the plane; of a field in space, find the ways yourself and draw a path along each",
    "line_animation_class": "the flow is no animation of each line but a sliver of it that goes by the time; `time_width` says how long it "
                            "is, `rate_func` how it goes",
}


def _clock(since):
    """The seconds since the flow began."""
    return X.time() if since is None else X.time(since=since)


class _FlowEnds(ManimAnimation):
    """The end of a flow (`StreamLines.end_animation`)."""

    _NO_LAG = "each of its lines ends when its sliver has passed, one after another already"

    def __init__(self, lines: StreamLines, how: tuple, **kwargs):
        self._how = how
        _, _, speed, width, _ = how
        self._whole = max(lines._times) * (1 + width + math.pi / 2) / speed
        super().__init__(lines, run_time=kwargs.pop("run_time", self._whole), suspend_mobject_updating=False, rate_func=_as_it_goes,
                         **kwargs)

    def _set_up(self) -> list:
        lines = self.mobjects[0]
        return list(zip([m.node for m in lines._submobjects], lines._times, lines._along(*self._how), strict=True))

    def _plan(self, compiler) -> None:
        for change in self.changes():  # what they go by from here on: they are whole when it is over
            compiler.bindings.say(self, change.node, change.prop, change.value(None, None))

    def changes(self) -> list[Change]:
        since, _, speed, width, _ = self._how
        gone = X.time(since=self)
        found, gone = _clock(since) - gone, X.maximum(gone, 0.0) * (speed * self._whole / self.run_time)
        out = []
        for node, time, along in self._ready():
            begun = along(found)  # how far its sliver was, and one that had not begun counts as past
            begun = X.where(begun <= 0.0, 1 + width, begun)
            lengths, left = gone / time, 1 + width - begun
            at, passing = begun + lengths, lengths < left
            drawn = X.sin(X.minimum(X.maximum(lengths - left, 0.0), math.pi / 2))
            ends = (X.where(passing, X.maximum(at - width, 0.0), 0.0),), (X.where(passing, X.minimum(at, 1.0), drawn),)
            out += [Change(node, prop, lambda p, cur, v=v: v) for prop, v in zip(("trim_start", "trim_end"), ends, strict=True)]
        return out

    def _leaves(self, shadow) -> None:
        """What a script finds when it is over (`timeline.script_state`), of the objects it knows them by."""
        lines = self.mobjects[0]
        shadow(lines)._flow = None
        for m in lines._submobjects:
            node = shadow(m).node
            node.trim_start, node.trim_end = 0.0, 1.0


def _as_it_goes(t):
    return t


# -- the ways points go -----------------------------------------------------------------------------
class _Field:
    """The field at many places at once: `(x, y) -> (u, v)`, arrays, NaN where it has no value. A function that can be written as
    an expression is asked once and worked out for all of them together; any other is asked at each place."""

    def __init__(self, func):
        self.func = func
        self.whole = _written_out(func)

    def __call__(self, x: np.ndarray, y: np.ndarray) -> np.ndarray:
        with np.errstate(all="ignore"):
            out = self._at_each(x, y) if self.whole is None else self.whole(x, y)
        return np.where(np.isfinite(out).all(axis=1, keepdims=True), out, np.nan)

    def _at_each(self, xs, ys) -> np.ndarray:
        out = np.empty((len(xs), 2))
        for i, at in enumerate(np.column_stack([xs, ys, np.zeros(len(xs))])):
            try:
                said = self.func(at)
                out[i] = _planar([float(c) for c in said])
            except ZeroDivisionError:
                out[i] = np.nan
            except (TypeError, DiagnosticError):
                if varies(list(as_point(said, "StreamLines' func"))):
                    raise ValueError(_CHANGES) from None
                raise
        return out


_CHANGES = ("StreamLines finds its lines once, where the scene is built, so its field can't follow a value or the time: "
            "`VectorField(func)` has arrows that do")


def _planar(said: list) -> list:
    if len(said) not in (2, 3):
        raise ValueError(f"StreamLines: func gives a vector of two or three components, not {len(said)}")
    if len(said) == 3 and (isinstance(said[2], X.Expr) or said[2] != 0):
        raise ValueError("StreamLines is planar: the vector at a point of the plane has z=0")
    return said[:2]


_OPS = {
    X.Op.Add: np.add, X.Op.Sub: np.subtract, X.Op.Mul: np.multiply, X.Op.Div: np.true_divide, X.Op.Neg: np.negative,
    X.Op.Pow: np.power, X.Op.Sqrt: np.sqrt, X.Op.Abs: np.abs, X.Op.Floor: np.floor, X.Op.Ceil: np.ceil, X.Op.Min: np.minimum,
    X.Op.Max: np.maximum, X.Op.Sin: np.sin, X.Op.Cos: np.cos, X.Op.Tan: np.tan, X.Op.Asin: np.arcsin, X.Op.Acos: np.arccos,
    X.Op.Atan: np.arctan, X.Op.Atan2: np.arctan2, X.Op.Sinh: np.sinh, X.Op.Cosh: np.cosh, X.Op.Tanh: np.tanh, X.Op.Exp: np.exp,
    X.Op.Log: np.log, X.Op.Lt: np.less, X.Op.Le: np.less_equal, X.Op.Eq: np.equal, X.Op.Not: np.logical_not,
    X.Op.And: np.logical_and, X.Op.Or: np.logical_or, X.Op.Mod: np.mod, X.Op.Select: np.where,
}


def _written_out(func):
    """`func` as a function of arrays, by its expression; None where it is none of these operations."""
    place = [X.param(0), X.param(1)]
    try:
        said = [X.lift(v) for v in func(np.array([*place, 0.0], dtype=object))]
    except Exception:  # it asks how large a number is, or calls what takes only numbers
        return None
    if any(e.has_time or e.op == X.Op.Read for v in said for e in X.leaves(v)):
        raise ValueError(_CHANGES)
    if len(said) == 3 and said[2].op == X.Op.Const and float(said[2]) == 0:
        said = said[:2]
    if len(said) != 2:
        return None
    order, seen, stack = [], set(), [(v, False) for v in reversed(said)]
    while stack:
        e, ready = stack.pop()
        if ready:
            order.append(e)
        elif id(e) not in seen:
            seen.add(id(e))
            if e.op != X.Op.Const and e.op != X.Op.Param and e.op not in _OPS:
                return None
            stack.append((e, True))
            stack += [(a, False) for a in e.args]

    def whole(x, y) -> np.ndarray:
        given, value = (x, y), {}
        for e in order:
            value[id(e)] = e.value if e.op == X.Op.Const else given[e.index] if e.op == X.Op.Param else \
                _OPS[e.op](*(value[id(a)] for a in e.args))
        return np.column_stack([np.broadcast_to(np.asarray(value[id(v)], dtype=float), x.shape) for v in said])

    return whole


def _lines(field, starts: np.ndarray, h: float, count: int, box, most: int):
    """Each line from `starts` that goes anywhere: its place among them, its curves, its places and the speeds there, and its time."""
    left, finer = np.arange(len(starts)), 1
    while len(left):
        ways = _Ways(field, starts[left], h / finer, count * finer, box)
        curves = ways.curves(most)
        for i in ways.lines.tolist():
            its = slice(0, ways.counts[i] + 1)
            yield int(left[i]), (curves[i], ways.places[i, its], ways.speeds[i, its]), ways.times(i)
        left, finer = left[ways.coarse] if finer < _FINEST else [], finer * 4


class _Ways:
    """The ways of points that start at `starts`: `places[i, k]` after `k * h` seconds and `speeds[i, k]` there, for `counts[i]` steps
    inside `box`. Steps of the fourth order. `coarse` are those on which the field turned or changed too much in a step, whose way is
    none: they are to be found in smaller ones."""

    def __init__(self, field: _Field, starts: np.ndarray, h: float, count: int, box):
        self.h = h
        n = len(starts)
        self.places, self.speeds = np.zeros((n, count + 1, 2)), np.zeros((n, count + 1, 2))
        self.counts = np.zeros(n, dtype=int)
        self.places[:, 0], self.speeds[:, 0] = starts, field(*starts.T)
        low, high = np.array(box[::2]), np.array(box[1::2])
        coarse = np.zeros(n, dtype=bool)
        going = np.flatnonzero(np.isfinite(self.speeds[:, 0]).all(axis=1) & self.speeds[:, 0].any(axis=1))
        for k in range(count):
            if not len(going):
                break
            at, a = self.places[going, k], self.speeds[going, k]
            b = field(*(at + h / 2 * a).T)
            c = field(*(at + h / 2 * b).T)
            d = field(*(at + h * c).T)
            at = at + h / 6 * (a + 2 * b + 2 * c + d)
            v = field(*at.T)
            much = np.maximum.reduce([np.hypot(*(x - a).T) for x in (b, c, d, v)]) > _TURN * np.hypot(*a.T)
            coarse[going[much]] = True
            stays = ~much & np.isfinite(v).all(axis=1) & np.isfinite(at).all(axis=1) & ((at >= low) & (at <= high)).all(axis=1)
            going = going[stays]
            self.places[going, k + 1], self.speeds[going, k + 1] = at[stays], v[stays]
            self.counts[going] = k + 1
        self.coarse = np.flatnonzero(coarse)
        moved = np.array([float(np.ptp(self.places[i, :m + 1], axis=0).max()) for i, m in enumerate(self.counts)])
        self.lines = np.flatnonzero((moved > 1e-6) & ~coarse)  # those that go anywhere

    def times(self, i: int) -> float:
        return float(self.counts[i]) * self.h

    def curves(self, most: int) -> dict[int, list[np.ndarray]]:
        """Of each line few cubic curves of equal times that lie `_CLOSE` to its way, `most` of them at most: their starts,
        handles and ends."""
        out, left, m = {}, self.lines, 1
        while len(left):
            n = self.counts[left]
            most_here = np.minimum(n, most)
            for pieces in np.unique(np.minimum(m, most_here)).tolist():  # a short line has as many as it has steps
                its = left[np.minimum(m, most_here) == pieces]
                at, speed = self._at(its, np.linspace(0, 1, pieces + 1)[None, :] * self.counts[its][:, None])
                third = speed * (self.counts[its] * self.h / pieces / 3)[:, None, None]
                curves = [at[:, :-1], at[:, :-1] + third[:, :-1], at[:, 1:] - third[:, 1:], at[:, 1:]]
                close = self._close(its, curves, pieces) | (np.minimum(self.counts[its], most) <= pieces)
                for i in np.flatnonzero(close):
                    out[int(its[i])] = [np.concatenate([c[i], np.zeros((pieces, 1))], axis=1) for c in curves]
            left = np.array([i for i in left.tolist() if i not in out], dtype=int)
            m = m + 1 if m < 4 else m * 3 // 2
        return out

    def _close(self, its, curves, pieces: int) -> np.ndarray:
        """Whether the curves go by each place that was found."""
        n = self.counts[its][:, None]
        k = np.arange(self.places.shape[1])[None, :]
        t = np.minimum(k / n, 1.0) * pieces
        i = np.minimum(t.astype(int), pieces - 1)
        s = (t - i)[..., None]
        ends = [np.take_along_axis(c, i[..., None], axis=1) for c in curves]
        drawn = (1 - s) ** 3 * ends[0] + 3 * s * (1 - s) ** 2 * ends[1] + 3 * s * s * (1 - s) * ends[2] + s ** 3 * ends[3]
        return (np.abs(drawn - self.places[its]).max(axis=2) * (k <= n)).max(axis=1) <= _CLOSE

    def _at(self, its, t: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Where the points are, and their speeds, at `t` steps."""
        k = np.minimum(t.astype(int), self.counts[its][:, None] - 1)
        s, its = (t - k)[..., None], its[:, None]
        p, q, u, v = self.places[its, k], self.places[its, k + 1], self.speeds[its, k] * self.h, self.speeds[its, k + 1] * self.h
        at = (1 + 2 * s) * (1 - s) ** 2 * p + s * (1 - s) ** 2 * u + s * s * (3 - 2 * s) * q + s * s * (s - 1) * v
        speed = 6 * s * (s - 1) * (p - q) + (1 - s) * (1 - 3 * s) * u + s * (3 * s - 2) * v
        return at, speed / self.h


# -- their colours ----------------------------------------------------------------------------------
def _paint(places: np.ndarray, values: np.ndarray, colors: tuple):
    """One colour, or a gradient through the line's box, for a line whose places have `values`, 0 the first of `colors` and 1 the
    last."""
    values = np.clip(values, 0.0, 1.0)
    if len(colors) == 1 or np.ptp(values) < _ONE_COLOR:
        return _mixed(colors, float(values.mean()))
    lo, hi = places.min(axis=0), places.max(axis=0)
    size = hi - lo
    q = np.where(size > 1e-6, (places - (lo + hi) / 2) / np.maximum(size / 2, 1e-9), 0.0)  # in halves of the box, as a direction counts
    slope = np.linalg.lstsq(np.column_stack([q, np.ones(len(q))]), values, rcond=None)[0][:2]
    if not np.hypot(*slope) > 1e-9:
        slope = np.eye(2)[int(size.argmax())]
    slope = slope / np.hypot(*slope)
    along = q @ slope
    reach = float(np.abs(along).max())
    t = (along / reach + 1) / 2
    # The colours at a few knots between which they run straight, least far from the values, and even where there are none.
    knots = np.linspace(t.min(), t.max(), 5)
    hats = np.maximum(1 - np.abs(t[:, None] - knots[None, :]) / (knots[1] - knots[0]), 0.0)
    even = .05 * (np.eye(5)[:-2] - 2 * np.eye(5)[1:-1] + np.eye(5)[2:])
    level = np.clip(np.linalg.lstsq(np.concatenate([hats, even]), np.concatenate([values, np.zeros(3)]), rcond=None)[0], 0.0, 1.0)
    straight = np.interp(knots, knots[[0, -1]], level[[0, -1]])
    kept = [k for k in range(5) if k in (0, 4) or abs(level[k] - straight[k]) > _ONE_COLOR]
    return LinearGradient({float(knots[k]): _mixed(colors, float(level[k])) for k in kept},
                          direction=(float(slope[0] * reach), float(slope[1] * reach)), mix="srgb")


def _mixed(colors: tuple, value: float):
    if len(colors) == 1:
        return colors[0]
    at = np.linspace(0, 1, len(colors))
    return parse_color(tuple(float(np.interp(value, at, [c[i] for c in colors])) for i in range(3)))


idioms.install(StreamLines, "class:StreamLines")
__all__ = ["StreamLines"]
