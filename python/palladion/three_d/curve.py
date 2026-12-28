"""`Curve3D`: a curve in space, a round tube that is lit as every solid is, or by the words of a stroke drawn as a line
(`lines.py`; which of the two it is where nothing says so: `lines.DRAWN`) (C5).

A line's rows are its points: numbers where it stands still, a formula of the row where it changes. The tube of a function that
traces is a formula's surface about it (`_formula`): it may follow a value, and it is drawn on by the share of its range
(`Create`). Points, or a function that needs numbers, make a mesh (`tubes.py`)."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import Surface, Table
from palladion.mobject.frame import add, is_live, matrix_quaternion, mul
from palladion.mobject.values import as_point, fold, is_expr
from palladion.paint.images import ImagePaint
from palladion.theme.colors import PURE_YELLOW

from . import lines, shapes, tubes
from .clear import ROUGHNESS
from .coloring import surface_look
from .images import OVER
from .lines import PIECES, LineHandle, fine, refuse_of_a_line, refuse_of_a_tube, refuse_two_widths, table_of
from .roundness import remeshed, rounded
from .solids import _number, _refuse, _size

_TUBE = 0.02  # the radius of one that nobody says how wide is
_LOOKS = 2048  # places a function is looked at to find how finely it bends
_MOST = 2048  # pieces along a curve
_LIVE = 192  # the fewest along one that changes: it may bend more later than it does at the start
_CLOSER = 2  # as many times the pieces for a line as for a tube, whose rows cost little: a camera may come four times as near
_ENDS = 3  # rings of each round end
_BLUNT = 0.98 * math.pi / 2  # how far a round end closes: at its very tip a surface has no direction


def _numbers(fn, ts) -> np.ndarray:
    """The points of a function at numbers."""
    return np.array([[float(c) for c in as_point(fn(float(t)), "a point of the curve")] for t in ts])


def _pieces_for(points: np.ndarray) -> int:
    """How many even pieces keep straight lines within OUTLINE_ERROR of a 4K pixel of the curve that runs evenly through
    `points`, and turn little from one to the next."""
    n = len(points) - 1
    bend = np.linalg.norm(points[2:] - 2 * points[1:-1] + points[:-2], axis=1) * n * n
    step = np.linalg.norm(np.diff(points, axis=0), axis=1) * n
    if not len(bend) or not bend.max() > 1e-9 * max(step.max(), 1e-300):
        return 1
    away = math.sqrt(bend.max() / (8 * shapes.OUTLINE_ERROR / shapes.PIXELS_PER_UNIT))
    speed = np.minimum(step[1:], step[:-1])
    turn = (bend / speed.clip(1e-6 * step.max())).max() / math.radians(12)
    return int(min(_MOST, max(4, math.ceil(away), math.ceil(turn))))


class _Traced(NamedTuple):
    """A function of one number as an author gave it, looked at."""

    traced: tuple | None  # its point as expressions of param 0; None for one that needs numbers
    at: object  # the function's number at a share of the range
    ends: tuple | None  # its first and its last as the scene starts, where they are known
    live: bool  # whether it changes as the scene plays
    found: np.ndarray | None  # its points at even shares
    span: tuple  # the numbers or values it goes from and to

    def closes(self, n: int) -> bool:
        """Whether its last point is its first, whatever the values are that it follows; not of fewer than three pieces."""
        if n < 3:
            return False
        if self.traced is None or not self.live:
            if self.found is None:
                return False
            ends, size = self.found[[0, -1]], np.ptp(self.found, 0).max()
            return bool(np.abs(ends[1] - ends[0]).max() <= 1e-6 * size)
        from palladion.timeline.mapped import _numbers as numbers
        from palladion.timeline.mapped import _Some

        for seed in (1, 2):
            try:
                points = [X.substitute(self.traced, {0: self.at(s)}) for s in (0.0, 0.37, 1.0)]
                first, middle, last = numbers([X.lift(c) for p in points for c in p], _Some(seed).leaf).reshape(3, 3)
            except Exception:  # noqa: BLE001 -- it reads what no number stands for here
                return False
            if not np.abs(last - first).max() <= 1e-6 * np.abs(middle - first).max():
                return False
        return True

    def pieces(self, samples: int | None) -> int:
        n = samples or (_pieces_for(self.found) if self.found is not None and len(self.found) > 2 else _LIVE)
        return min(_MOST, max(_LIVE, 2 * n)) if self.live and samples is None else n


def _trace(fn, t_range, what: str) -> _Traced:
    try:
        low, high = (fold(v) for v in tuple(t_range)[:2])
    except (TypeError, ValueError):
        _refuse(f"{what}(t_range={t_range!r}): (first, last), where the function's number starts and ends")
    if low is high or not is_live(low, high) and not (math.isfinite(low) and math.isfinite(high) and low != high):
        _refuse(f"{what}(t_range={t_range!r}): (first, last), two different numbers, or values that change")
    try:
        traced = tuple(X.lift(c) for c in as_point(fn(X.param(0)), "a point of the curve"))
    except Exception:  # noqa: BLE001 -- it needs a number (math, an if): looked at with numbers below, where an error shows
        traced = None
    ends = (low, high) if not is_live(low, high) else _at_start((X.lift(low), X.lift(high)), np.zeros(1))
    ends = None if ends is None else tuple(float(v) for v in np.ravel(ends))
    live = is_live(low, high) or traced is not None and any(c.has_time for c in traced)
    if traced is None and live:
        _refuse(f"{what}(t_range=...) follows a value, and this function needs numbers: write it with palladion's functions "
                "(P.expr.sin, P.expr.where), not math's or an if")
    ts = None if ends is None else ends[0] + (ends[1] - ends[0]) * np.linspace(0, 1, _LOOKS + 1)
    found = _numbers(fn, ts) if traced is None else None if ts is None else _at_start(traced, ts)
    if found is not None and not np.isfinite(found).all():
        if not live:
            i = int(np.nonzero(~np.isfinite(found).all(1))[0][0])
            _refuse(f"{what}(...): the function has no finite value at {ts[i]:.4g}: give it a t_range "
                    "that leaves that out")
        found = found[np.isfinite(found).all(1)]
    return _Traced(traced, lambda s: add(low, mul(s, add(high, mul(-1.0, low)))), ends, live, found, (low, high))


def _given(points, what: str) -> np.ndarray:
    """The points of a curve as numbers, a copy of our own."""
    try:
        p = np.array([[float(c) for c in as_point(q, "a point of the curve")] for q in points])
    except TypeError:
        _refuse(f"{what}(...): a function of one number that gives a point, or a list of points, numbers all")
    if not np.isfinite(p).all():
        _refuse(f"{what}(...): point {int(np.nonzero(~np.isfinite(p).all(1))[0][0])} is not finite")
    return p


def _line_between(points, closed: bool, smooth: bool, what: str, finer: float = 1.0) -> tuple[np.ndarray, np.ndarray, int]:
    """The straight pieces of the curve through points, and the share of it that each of their ends stands at: as many points
    as were given, evenly; and how many those are. A closed one's first point is not said again, and its shares have one more,
    the last."""
    p = _given(points, what)
    if closed and len(p) > 1 and np.linalg.norm(p[0] - p[-1]) <= 1e-9 * np.ptp(p, 0).max():
        p = p[:-1]
    apart = tubes.distinct(p) if len(p) else np.zeros(0, int)
    if len(apart) < (3 if closed else 2):
        _refuse(f"{what}(...): at least {'three' if closed else 'two'} points in different places")
    shares = np.append(apart, len(p)) / len(p) if closed else apart / apart[-1]
    if not smooth:
        return p[apart], shares, len(p)
    line, at = tubes.bent(p[apart], closed, finer * shapes.OUTLINE_ERROR / shapes.PIXELS_PER_UNIT)
    return line, np.interp(np.append(at, len(apart)) if closed else at, np.arange(len(shares)), shares), len(p)


class Curve3D(LineHandle):
    """`Curve3D(fn, t_range=(0, 1))`: the points `fn(t) -> (x, y, z)`, or `Curve3D(points)`: a curve through them that is
    smooth where they bend and keeps the corners; `smooth=False` joins them with straight pieces, `closed=True` the last
    to the first.

    It is one of three things:

    - With `stroke_width=4`, the width of every stroke, it is a drawing: a line in its `color` as that is written, on which no lamp
      shines and which throws no shadow, as wide on the screen wherever it stands and however it is scaled.
    - With `emission=P.YELLOW` it is light of its own, `emission_strength=` how much: at 1 as bright as white paper in full light,
      and what is above it blooms, where the frame has a bloom. The film's look develops it as it develops all light.
    - With `thickness=.02`, a radius in the units of the scene, and as it stands, it is a thing: a round tube that is lit and throws
      a shadow, with `roughness=`, `metalness=` and what else lies over a solid: `sheen=` for a scarf or wool, `coat=`, `anisotropy=`.

    Solids hide each of the three. The two lines are drawn on Linux, not on a Mac yet. Of a line, and asking for one:
    `blend="plus"` or `"screen"` has it add to what is behind it, `motion_blur=` is the share of the shutter it is seen for (1 as
    filmed, 0 sharp; it sends as much light either way), and `cap_style=` how it ends: "round", "butt" or "square". Motion smears a
    drawing over three times its width at most, so that it can be followed, and a light as far as it goes; `smears=False` holds a
    light to that too, a field line, an axis of light, and `smears=True` frees a drawing. `glow=True`, or a `P.Glow(...)`, has it glow
    as a stroke does in 2D: light round it in the picture, which what stands before the line hides and which lights nothing beside it.

    A function may follow a value: `Curve3D(lambda t: (t, k.value * t, 0))`. One that needs numbers (`math.sin`, an
    `if`) is drawn as it stands when it is made. `samples` is how many pieces it is drawn in, along its range, and by
    itself follows how much the curve bends; how thin a tube is, or where it goes later, may ask for more.

    An image or a `material=` makes it a tube too, and lies on it with u along it, from 0 to 1, and v once round: by length along points,
    evenly in the function's own number otherwise.

    `Create` draws it on, and a tube through points too, from its start alone. `track.pointwise_become_partial(track, 0,
    share.value)` keeps as much of it as a value says.

    `clear="glass"`, or a `P.Clear`, makes it a clear rod that bends what is seen through it."""

    _closes = (False, True)

    def __init__(self, curve, t_range=(0, 1), thickness=None, color=None, *, stroke_width=None, closed: bool = False, smooth: bool = True,
                 samples: int | None = None, metalness=None, roughness=None, specular=None, emission=None, emission_strength=1, unlit: bool | None = None,
                 blend: str | None = None, motion_blur=None, smears: bool | None = None, cap_style=None, casts_shadows: bool | None = None,
                 lights_others: float | None = None, material=None, inside=None, glow=None, clear=None, key: str | None = None, **over):
        what = type(self).__name__
        if wrong := [k for k in over if k not in OVER]:
            raise TypeError(f"{what}() got an unexpected keyword argument {wrong[0]!r}")
        if samples is not None and (isinstance(samples, bool) or not isinstance(samples, (int, np.integer)) or samples < 1):
            _refuse(f"{what}(samples={samples!r}): how many pieces it is drawn in, a whole number of at least 1")
        if callable(curve) and closed:
            _refuse(f"{what}(closed=True) is for a list of points: a function is closed where it comes back to its start")
        if not callable(curve) and (np.shape(t_range) != (2,) or tuple(t_range) != (0, 1)):
            _refuse(f"{what}(points, {t_range!r}): t_range is for a function; how thick it is goes by its name, thickness=.1")
        self._formula = self._line = None
        if thickness is None and (material is not None or over or isinstance(color, ImagePaint)):
            thickness = _TUBE  # a line has one colour
        of_a_line = stroke_width, emission, blend, motion_blur, smears, cap_style, None if glow is False else glow
        if thickness is None and not lines.DRAWN and all(word is None for word in of_a_line):
            thickness = _TUBE
        if clear is not None and thickness is None and stroke_width is None:
            thickness = _TUBE  # a line has no inside
        if thickness is None:
            if clear is not None:
                refuse_of_a_tube(what, "clear")
            rows, closed = self._rows_of(curve, t_range, samples, what) if callable(curve) else self._rows_through(curve, closed, smooth, what)
            self._draw(rows, closed=closed, color=color, default=PURE_YELLOW, stroke_width=stroke_width, emission=emission,
                       emission_strength=emission_strength, unlit=unlit, blend=blend, motion_blur=motion_blur, smears=smears, cap_style=cap_style,
                       casts_shadows=casts_shadows, key=key, roughness=roughness, metalness=metalness, specular=specular, lights_others=lights_others,
                       inside=inside, glow=glow)
            return
        if stroke_width is not None:
            refuse_two_widths(what)
        refuse_of_a_line(what, blend=blend, motion_blur=motion_blur, smears=smears, cap_style=cap_style)
        r = _size(thickness, what, "thickness")
        look = dict(casts_shadows=casts_shadows is None or casts_shadows, lights_others=1 if lights_others is None else lights_others, key=key,
                    type_name=what)
        node = self._of_function(curve, t_range, r, samples, look, what) if callable(curve) else self._of_points(curve, r, closed, smooth, look, what)
        self._thick, closes = r, (closed, True)
        surface_look(node, what, material=material, clear=clear, color=color, default=PURE_YELLOW, metalness=0.0 if metalness is None else metalness,
                     roughness=ROUGHNESS if roughness is None else roughness, specular=1.0 if specular is None else specular, emission=emission,
                     emission_strength=emission_strength, unlit=bool(unlit), own_thickness=None if clear is None else self._own_thickness(),
                     closes=closes, **over)
        node.mathematics = "formula" if callable(curve) else "body"
        super().__init__(node)
        self._closes = closes
        if inside is not None:
            self.inside = inside
        self._first_effects(None, glow)

    # What goes along it (`flow/ways.py`) reads one of these: its formula and what that goes from and to, or its points in the
    # scene's numbers and whether it is closed.
    _curve = _through = None
    _centre = None  # its points in the scene's numbers, close to each other, where it stands still: a camera's way (`pace.py`)

    def _rows_of(self, fn, t_range, samples, what: str):
        """The rows of a line by a function: numbers where it stands still, else a formula of the row. They are even in its
        parameter, and so is what is there of it at each share, as Manim's is. And whether it comes back to its start: its last
        piece then leads there, so that it has no two ends that lie on each other."""
        t = _trace(fn, t_range, what)
        n = samples or max(t.pieces(None) * _CLOSER, PIECES)
        closed = t.closes(n)
        self._centre = None if t.live else t.found
        if t.traced is None:
            line = _numbers(fn, np.linspace(*t.ends, n + 1))[:n + 1 - closed]
            self._through = line, closed
            return table_of(line), closed
        self._curve = t.traced, *t.span
        if any(e.op == X.Op.Column and not e.args for e in X.leaves(*t.traced)):
            _refuse(f"{what}(...): its function reads the row of a copy, and what is drawn as a line has rows of its own: draw it as a "
                    "round tube, thickness=, which each copy may have in a shape of its own")
        still = None if t.live else _at_start(t.traced, t.ends[0] + (t.ends[1] - t.ends[0]) * np.linspace(0, 1, n + 1))
        if still is not None:
            return table_of(still[:n + 1 - closed]), closed
        return table_of(X.substitute(t.traced, {0: t.at(mul(1 / n, Table.row()))}), rows=n + 1 - closed), closed

    def _rows_through(self, points, closed: bool, smooth: bool, what: str):
        """The rows of a line through points, each of those at an even share of it."""
        line, shares, given = _line_between(points, closed, smooth, what, 1 / _CLOSER**2)
        self._through, self._centre = (line, closed), np.vstack([line, line[:1]]) if closed else line
        if not closed:
            line, shares = fine(line, shares)
            return table_of(line, along=shares), False
        # Its rows are even in the share, since a table's own shares have none for the piece that leads back.
        most = int(np.bincount(np.minimum(shares[:-1] * given + 1e-9, given - 1).astype(int)).max())
        count = given * max(min(2 * most, max(8, _MOST * 4 // given)), -(-PIECES // given))
        line = np.vstack([line, line[:1]])
        return table_of(np.stack([np.interp(np.arange(count) / count, shares, line[:, k]) for k in range(3)], 1)), True

    def _own_thickness(self) -> float | None:
        return None if self._formula is None or is_expr(self._thick) else 2 * self._thick  # a rod's

    def _of_points(self, points, r, closed: bool, smooth: bool, look: dict, what: str):
        r = _number(r, what, "thickness", "the curve is a fixed shape; animate its colour or opacity, or give the curve as "
                    "a function")
        points = _given(points, what)  # which are asked again as the scene is compiled
        finer = (lambda k: _line_between(points, closed, True, what, shapes.PIXELS_PER_UNIT / k)[0]) if smooth else None
        return self._tube_of(*_line_between(points, closed, smooth, what)[:2], r, closed, look, finer)

    def _tube_of(self, line: np.ndarray, shares: np.ndarray, r: float, closed: bool, look: dict, finer=None):
        """The mesh of a tube along straight pieces; `finer`: those of a tube of which a unit is so many pixels, where they are more."""
        self._line = line, r, shapes.sides_for(r), closed, shares
        self._through = line, closed
        self._centre = np.vstack([line, line[:1]]) if closed else line
        shape = tubes.tube(*self._line[:4])
        node = Surface(mesh=shape.mesh, uvs=shape.uvs, shuts=True, **look)
        node.closed = True
        rounded(node, r, r, remeshed(lambda k: tubes.tube(line if finer is None else finer(k), r, shapes.sides_for(r, k), closed)))
        return node

    def _of_function(self, fn, t_range, r, samples, look: dict, what: str):
        t = _trace(fn, t_range, what)
        n = t.pieces(samples)
        sides = shapes.sides_for(r) if not is_expr(r) else 32
        if t.traced is None:
            if is_expr(r):
                _refuse(f"{what}(thickness=...) follows a value, and this function needs numbers: write it with palladion's "
                        "functions (P.expr.sin, P.expr.where), not math's or an if")
            return self._tube_of(*_line_between(_numbers(fn, np.linspace(*t.ends, n + 1)), False, False, what)[:2], r, False, look)
        self._centre = None if t.live else t.found
        away = _away(np.diff(t.found, axis=0)) if t.found is not None and len(t.found) > 2 else (0.0, 0.0, 1.0)
        slope = _slope(t.traced, None if t.ends is None else t.ends[0] + (t.ends[1] - t.ends[0]) * np.linspace(0, 1, n + 1))
        self._curve = t.traced, *t.span
        self._formula = lambda start, end: _tube(t.traced, slope, t.at, r, n, away, start, end)
        node = Surface(self._formula(0.0, 1.0), u_range=(0, 1), v_range=(0, 1), samples=(n + 2 * _ENDS + 1, sides + 1),
                       shuts=True, **look)
        if not is_expr(r):
            rounded(node, r, r, lambda node, k: setattr(node, "samples", (node.samples[0], shapes.sides_for(r, k) + 1)))
        node.tube = self._formula  # what a part of it is made by (`lines.bind`)
        return node

    def _part(self, start, end):
        return self._formula(start, end)

    def _points(self) -> np.ndarray:
        kept = self.__dict__.get("_all_points")
        return super()._points() if kept is None else kept

    def _reveal(self, start, end) -> list:
        if self._line is None:
            return super()._reveal(start, end)
        from palladion.timeline.animation import Change

        if self.node.clear is not None:
            raise NotImplementedError(f"{self!r} is a clear rod through points, which is not drawn on bit by bit: bring it in with FadeIn, or "
                                      "give the curve as a function, which Create draws on")
        if start is not None:
            raise NotImplementedError(f"a part of {self!r}, a curve through points, that leaves its start: it is drawn on from "
                                      "its start (Create), and does not leave it. A Curve3D of a function does")
        if "_stretches" not in self.__dict__:
            self._in_stretches()

        whole = lambda p: X.where(end(p) >= 1 - 1e-6, 1.0, 0.0)  # noqa: E731

        def until(first, last):
            def size(p, cur):
                part = X.minimum(X.maximum((end(p) - first) / (last - first), 0.0), 1.0)
                there = X.where(part > 0, 1.0, 0.0) * (1.0 - whole(p))  # none of it before the curve comes to it
                return there, there, part * (1.0 - whole(p))
            return size

        return [Change(self._rest, "scale", lambda p, cur: (whole(p),) * 3),
                *(Change(node, "scale", until(a, b)) for a, b, node in self._stretches)]

    def _in_stretches(self) -> None:
        """Makes the tube of its round start and, as nodes below it, the rest of it, shown when all of it is drawn, and the
        nearly straight pieces that are shown until then: they end in one another, which shows where they are seen through."""
        *line, shares = self._line
        node = self.node
        self._all_points = self._points()
        start, rest, pieces = tubes.stretches(*line)
        reads = [("base_color", 3), ("emission", 3), ("metalness", 1), ("roughness", 1), ("specular", 1)]
        if node.shader is None:  # even a plain tube may be varnished later; a shader supplies its own finish
            reads.extend((("coat", 1), ("coat_roughness", 1), ("sheen", 3), ("sheen_roughness", 1)))
            # Stating anisotropy asks for mesh tangents, even when it is zero.
            said = node.base("anisotropy")
            if is_expr(said) or np.any(said):
                reads.extend((("anisotropy", 1), ("anisotropy_turn", 1)))
        whole = {name: tuple(node.read(name, i) for i in range(n)) for name, n in reads}

        def below(shape, key):
            part = Surface(mesh=shape.mesh, uvs=shape.uvs, shuts=True, casts_shadows=node.casts_shadows, lights_others=node.lights_others, key=key, type_name="Stretch")
            for name, value in whole.items():
                setattr(part, name, value if len(value) == 3 else value[0])
            part.shader, part.maps, part.cut, part.mathematics = node.shader, node.maps, node.cut, node.mathematics
            node.add(part)
            return part

        self._rest, self._stretches = below(rest, "rest"), []
        for i, piece in enumerate(pieces):
            part = below(piece.shape, f"stretch{i}")
            part.translation, part.rotation = tuple(piece.place), matrix_quaternion(piece.turn)
            part.scale = (0.0, 0.0, 0.0)
            self._stretches.append((shares[int(piece.first)], shares[int(piece.last)], part))
        # The camera is in the tube or not, and in no part of it alone: each has the box round all of it.
        low, high = self._all_points.min(axis=0), self._all_points.max(axis=0)
        corners = np.array([[(low, high)[k >> a & 1][a] for a in range(3)] for k in range(8)])
        node.closed_box = self._rest.closed_box = (*low, *high)
        for piece, (*_, part) in zip(pieces, self._stretches, strict=True):
            own = (corners - np.asarray(piece.place)) @ np.asarray(piece.turn)
            part.closed_box = (*own.min(axis=0), *own.max(axis=0))
        node.mesh, node.uvs, node.rounder, node.closed = start.mesh, start.uvs, None, False  # it is drawn in parts from here on, none of them shut


def _at_start(traced, *at: np.ndarray) -> np.ndarray | None:
    """The formula's points, at these values of its parameters, as the scene starts, or None where that is not known."""
    from palladion.layout.ink import _Over

    class Start(_Over):
        def value(self, e, frame):
            return 0.0 if e.op == X.Op.Time else super().value(e, frame)

    over = Start(list(at), {})
    try:
        with np.errstate(all="ignore"):
            return np.stack([np.broadcast_to(np.asarray(over.value(X.lift(c), None), float), at[0].shape) for c in traced], 1)
    except Exception:  # noqa: BLE001 -- it reads where another object is, which the engine alone knows
        return None


def _away(steps: np.ndarray) -> tuple:
    """The direction that a curve of these steps comes least near to: its rings are laid out by the turn from the
    opposite one, which is unsteady there alone."""
    long = np.linalg.norm(steps, axis=1)
    ways = steps[long > 1e-9 * max(long.max(), 1e-300)]
    if not len(ways):
        return 0.0, 0.0, 1.0
    ways /= np.linalg.norm(ways, axis=1, keepdims=True)
    k = np.arange(400) + 0.5
    z, a = 1 - k / 200, k * math.pi * (1 + math.sqrt(5))
    tries = np.stack([np.sqrt(1 - z * z) * np.cos(a), np.sqrt(1 - z * z) * np.sin(a), z], 1)
    return tuple(float(c) for c in tries[np.argmin((tries @ ways.T).max(1))])


def _slope(traced, at) -> tuple | None:
    """The formula's derivative, or None where it has none that can be written, or none at one of the places `at` where it
    is drawn: the end of a square root, a point where the curve stands still."""
    from palladion.plot._derivative import derivative

    try:
        slope = derivative(traced)
    except NotImplementedError:
        return None
    found = None if at is None else _at_start(slope, at)
    if found is not None:
        size = np.linalg.norm(found, axis=1)
        if not np.isfinite(size).all() or not size.min() > 1e-6 * size.max():
            return None
    return slope


def _tube(traced, slope, at, r, n: int, away, start, end):
    """The surface (along, round), each from 0 to 1, of a tube about the traced curve from share `start` of it to `end`."""
    M = _facing(away)  # to coordinates where `away` is -z

    def surface(u, v):
        k = u * (n + 2 * _ENDS)
        low = X.minimum(X.maximum((_ENDS - k) / _ENDS, 0.0), 1.0) * _BLUNT
        high = X.minimum(X.maximum((k - n - _ENDS) / _ENDS, 0.0), 1.0) * _BLUNT
        s = X.minimum(X.maximum((k - _ENDS) / n, 0.0), 1.0)
        s = add(start, mul(add(end, mul(-1.0, start)), s))
        p = X.substitute(traced, {0: at(s)})
        if slope is not None:
            d = X.substitute(slope, {0: at(s)})
            back = fold(at(1.0) < at(0.0))
            if is_expr(back) or back:
                d = [X.where(back, -c, c) if is_expr(back) else -c for c in d]
        else:  # a difference, wide enough for the 32 bits a GPU counts in
            a, b = (X.substitute(traced, {0: at(X.minimum(X.maximum(s + e, 0.0), 1.0))}) for e in (-4e-3, 4e-3))
            d = [y - x for x, y in zip(a, b, strict=True)]
        d = [add(add(mul(M[i, 0], d[0]), mul(M[i, 1], d[1])), mul(M[i, 2], d[2])) for i in range(3)]
        long = X.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
        x, y, z = (c / long for c in d)
        # The turn that takes z to (x, y, z) the short way, of the two directions across.
        h = 1.0 / (1.0 + z)
        c, w = X.cos(2 * math.pi * v), -X.sin(2 * math.pi * v)  # so that along x round points out
        across = (add(c * (1 - x * x * h), w * (-x * y * h)), add(c * (-x * y * h), w * (1 - y * y * h)), -(c * x + w * y))
        reach, out = r * (X.sin(high) - X.sin(low)), r * X.cos(low + high)
        local = [reach * a + out * b for a, b in zip((x, y, z), across, strict=True)]
        return tuple(p[i] + M[0, i] * local[0] + M[1, i] * local[1] + M[2, i] * local[2] for i in range(3))

    return surface


def _facing(away) -> np.ndarray:
    """A turn that takes `away` to -z."""
    z = -np.asarray(away, float) / np.linalg.norm(away)
    x = np.cross(np.eye(3)[np.argmin(np.abs(z))], z)
    x /= np.linalg.norm(x)
    return np.stack([x, np.cross(z, x), z])


__all__ = ["Curve3D"]
