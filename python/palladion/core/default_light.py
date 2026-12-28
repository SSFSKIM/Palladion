"""The lamps of a scene that states none: sets of far lamps, in one table, and where they stand.

- They are far away, with a width in the sky, so nothing has to be fitted to a scene's size, and nothing is left in the dark
  where a camera draws back or travels.
- They stand still in the world, round from the camera's middle place over the shot (`_turn`), so that a camera that goes
  round a thing sees its lit and its shaded side.
- They are there so that the scene is lit: what shuts one of them out of most of what the camera sees, a sky painted on a
  ball, the walls and the ceiling of a room, throws none of its shadow (`_Seen.shuts_out`).

All of it follows from the scene alone, as its author wrote it."""

from __future__ import annotations

import contextlib
import math
from collections.abc import Callable
from dataclasses import dataclass, replace

import numpy as np

from palladion.core import lighting
from palladion.core import nodes as N
from palladion.core.lighting import KEY, LAMPS, _facing, _grid, _in, _in_picture, _Start, _Unknown, first_lit
from palladion.core.tables import Copies
from palladion.expr import Expr, Op
from palladion.ir import schema_fb as fb


@dataclass(frozen=True)
class Far:
    """One far lamp: `round` degrees to the right of the camera's middle place (negative: to its left, 180: opposite), `up`
    degrees above the ground, or with `of_camera` above where the camera stands; the `lux` it gives what faces it; its
    colour in linear light; how `wide` it looks, in radians, or (wide, high) of a window; whether it casts shadows."""

    name: str
    round: float
    up: float
    lux: float
    color: tuple[float, float, float]
    wide: float | tuple[float, float]
    casts: bool = True
    of_camera: bool = False


@dataclass(frozen=True)
class Set:
    """`least`: lux and colour of what comes from all round and only what is near darkens, so that an underside is no hole.
    `sent`: whether the scene's surfaces send on what the lamps give them. `sky`: a sky's lux, its colours overhead, at the
    horizon and of the ground. `room`: whether polished things mirror a room, or the open, where nothing stands (`reflections`)."""

    lamps: tuple[Far, ...]
    least: tuple[float, tuple[float, float, float]] | None = None
    sent: bool = True
    room: bool = True
    sky: tuple[float, tuple, tuple, tuple] | None = None


# The lux of "day" are such that a stated colour is drawn as stated, or a little darker, where the main lamp falls on it, in the
# open and in a room, with what comes from all round and from other things added.
SETS = {
    # One strong warm lamp from the side, which shows form, and a cool edge from behind, tall, so that the second shadow that it
    # throws towards the camera is too soft to be seen. Both are windows: what is polished mirrors them, and a window 17 by 25
    # degrees large, or a strip of 7 by 34, says how a thing is curved, where a disc says that there is a lamp.
    "day": Set((Far("main", -65, 30, 3.2, (1.0, .94, .86), (.30, .44)), Far("edge", 120, 22, 1.2, (.55, .72, 1.0), (.12, .59))),
               least=(.2, (.80, .87, 1.0))),
    # Even and nearly white, for colours that are read: the main lamp high behind the subject, an edge from the other side and a
    # soft light beside the camera.
    "clean": Set((Far("main", -141, 57, 4.0, (1.0, .94, .86), .61),
                  Far("edge", 110, 20, 1.7, (.50, .70, 1.0), .42, casts=False),
                  Far("fill", 15, -8, 1.0, (.70, .78, 1.0), .46, casts=False, of_camera=True)),
                 least=(.2, (.92, .95, 1.0)), sent=False, room=False),
    "evening": Set((Far("main", -50, 18, 4.5, (1.0, .62, .33), .02), Far("edge", 150, 22, .8, (.50, .60, 1.0), .4)),
                   sky=(.5, (.36, .52, .95), (.85, .62, .60), (.28, .22, .20))),
    "backlit": Set((Far("main", 160, 26, 4.5, (1.0, .84, .66), .15), Far("front", -60, 24, .9, (.82, .90, 1.0), .3, casts=False)),
                   least=(.12, (.90, .94, 1.0))),
    "night": Set((Far("main", -150, 30, 2.6, (.50, .68, 1.0), .06), Far("lamp", 70, 14, .9, (1.0, .62, .30), .2)),
                 least=(.1, (.50, .65, 1.0))),
}
# For a scene with a figure, whose face is what one looks at: the same windows, with the main one nearer to the camera, so that both
# eyes are lit and the nose throws a soft shadow; a stronger edge from further behind, which parts dark hair from a dark ground; and a
# soft light from beside the camera, level with it, so that a cheek turned away keeps its form and the ground gets nothing of it.
SETS["portrait"] = Set((replace(SETS["day"].lamps[0], round=-46, up=28, lux=4.6),
                        replace(SETS["day"].lamps[1], round=132, up=26, lux=3.7, wide=(.35, .59)),
                        Far("fill", 34, -4, 1.2, (.74, .82, 1.0), .46, casts=False, of_camera=True)), least=SETS["day"].least)
# What each looks like, for who asks for another.
SAID = {"day": "one warm lamp from the side and a cool edge, which a lit scene has without a word",
        "portrait": "the same for faces, which a scene with a figure in it has without a word",
        "clean": "even and nearly white, as a mathematical surface on a bare page has it",
        "evening": "a low sun, and a sky with a pink horizon",
        "backlit": "the main lamp behind things, for leaves, fur, glass and mist",
        "night": "blue and dim, with one warm lamp, for things that glow"}
# The set of a scene that states no lamp, and of one that has a figure at any time: it is one light from the first frame to the last.
DEFAULT, WITH_A_FIGURE = "day", "portrait"

STEP = math.radians(15)  # a shot whose camera moves turns the lamps by whole steps, so that a small change of a move turns none
FIRST = .1  # how much more the first view counts than its share of the shot: it decides where the rest is as good as even
LOOKS = 32  # instants that a shot is looked at


def lamps(order: list[tuple[N.Node, int]], what: Set, frames=None, around: bool = True) -> list[N.Light]:
    """The lights of `what` for the scene whose nodes `order` holds. `frames()` gives where the intervals of its timeline
    lie, and its length, in seconds. `around`: whether the set gives what comes from all round, too."""
    lit = first_lit(order)
    if lit is None:
        return []
    views = _views(order, frames)
    turn, height = _turn(views)
    out, seen = [], None
    for far in what.lamps:
        azimuth = turn + math.radians(far.round)
        above = min(math.radians(far.up) + (height if far.of_camera else 0.0), math.pi / 2)
        way = np.array([math.cos(above) * math.cos(azimuth), math.cos(above) * math.sin(azimuth), math.sin(above)])
        lamp = N.Light(kind="directional", angular_size=far.wide, casts_shadows=far.casts, key=KEY + far.name)
        lamp.rotation, lamp.color, lamp.illuminance = _facing(way), far.color, far.lux
        if far.casts:
            seen = _Seen(order, views) if seen is None else seen
            lamp.casts_not = seen.shuts_out(way)
        out.append(lamp)
    if what.sky is not None and around:
        lux, over, horizon, ground = what.sky
        lamp = N.Light(kind="sky", color=over, horizon=horizon, ground=ground, casts_shadows=True, key=KEY + "sky")
        lamp.illuminance = lux
        out.append(lamp)
    if what.least is not None and around:
        lamp = N.Light(kind="fill", key=KEY + "round")
        lamp.illuminance, lamp.color = what.least
        out.append(lamp)
    for lamp in out:
        lamp.site = lit.site  # a report on one names the surface it is there for
    return out


def shadows_of_silent(order: list[tuple[N.Node, int]], clean: bool = False, frames=None) -> None:
    """Whether the author's own lamps that say nothing of shadows (`Light.silent`) throw them, written on each: they do, like a
    `P.Lamp`, but not over mathematics on a bare page (`clean`), nor where a surface states a colour above white, whose author has
    worked its light out. What such a lamp stands in, and the walls that would shut it out of most of the picture, let it through."""
    silent = [(i, n) for i, (n, _) in enumerate(order) if isinstance(n, N.Light) and n.silent and n.light_kind in LAMPS]
    if not silent:
        return
    throws, places, seen = lighting.DEFAULT_SHADOWS and not clean and not lighting.brighter_than_white(order), None, None
    for i, lamp in silent:
        through = ()
        if throws and not lamp.only:
            if seen is None:
                places, seen = lighting.places(order), _Seen(order, _views(order, frames))
            if (place := places[i]) is None or not np.isfinite(place).all():
                pass
            elif lamp.light_kind != fb.LightKind.Directional:
                through = seen.shut_in(place[:3, 3])
            elif (long := math.sqrt(place[:3, 2] @ place[:3, 2])) > 0:
                through = seen.shuts_out(place[:3, 2] / long)
        lamp.shadows(throws, through)


def mirrored(order: list[tuple[N.Node, int]], what: Set, name: str | None, frames=None, background=(0.0, 0.0, 0.0)) -> list[N.Light]:
    """What polished things mirror where nothing stands: the picture `name`, or with None the one that the scene has by itself, if any."""
    from palladion.core import reflections

    lit = first_lit(order)
    if lit is None or not (polished := reflections.polished(order)) or name is None and (name := reflections.by_itself(_things(order), polished)) is None:
        return []
    out = reflections.light(reflections.drawn(name, what.lamps[0], background), _turn(_views(order, frames))[0])
    out.site = lit.site
    return [out]


# -- where the camera is ------------------------------------------------------------------------------------------------


class _Then(_Start):
    """The value of an expression at the time `t` of the film: a property is what its clips make of it there."""

    def __init__(self, t: float, frames, params: tuple = (), depth: int = 0) -> None:
        super().__init__()
        self.t, self.frames, self.params, self.depth = t, frames, params, depth
        self.moves = False  # whether something met follows the time

    def at(self, t: float, params: tuple = ()) -> _Then:
        if self.depth > 40:
            raise _Unknown
        then = self if t == self.t and not params and not self.params else _Then(t, self.frames, params, self.depth + 1)
        if then is not self:
            then.reading = set(self.reading) if t == self.t else set()
        return then

    def value(self, e, frame) -> np.float64:
        if e.op == Op.Time:
            self.moves = True
            return np.float64(self.t)
        if e.op == Op.Param and e.index < len(self.params):
            return np.float64(self.params[e.index])
        if e.op == Op.Read and e.owner.captured:
            raise _Unknown  # what a clip took down as it began: `_clip` has it read there
        return super().value(e, frame)

    def component(self, node, prop: int, k: int) -> np.float64:
        clips = [c for c in node._clips if c.prop.pid == prop]
        if not clips:
            return super().component(node, prop, k)
        self.moves = True
        got, more = self._held(node, prop, k, [c for c in clips if not c.additive], None), 0.0
        for c in clips:
            if c.additive:
                start, end = self._span(c)
                if prop == N.P.Rotation:
                    raise _Unknown
                if self.t >= start and not (c.release and self.t >= end):
                    more += self._clip(node, prop, k, c, clips, min(self.t, end))
        return np.float64(got + more)

    def _span(self, c) -> tuple[float, float]:
        try:
            return self.frames()[0][id(c.interval)]
        except KeyError:
            raise _Unknown from None

    def _held(self, node, prop: int, k: int, clips: list, before) -> float:
        """What the clips of a property give at this time: the one that runs, else the last that ended and holds; of those that
        start earlier than `before`, a clip."""
        last = None
        for c in clips:
            start, end = self._span(c)
            if c is before or start > self.t or (c.release and self.t >= end) or (before is not None and start >= self._span(before)[0]):
                continue
            if last is None or (start, end) >= last[0]:
                last = (start, end), c
        if last is None:
            return float(super().component(node, prop, k))
        return self._clip(node, prop, k, last[1], clips, min(self.t, last[0][1]))

    def _clip(self, node, prop: int, k: int, c, clips: list, t: float) -> float:
        start, end = self._span(c)
        progress = 1.0 if end <= start else (t - start) / (end - start)

        def read(values, then) -> float:
            if isinstance(values, N.FromCurrent):
                return then._held(node, prop, k, [x for x in clips if not x.additive], c)
            return float(then.at_start(values[k])) if isinstance(values[k], Expr) else float(values[k])

        if c.kind == "tween":
            shaped = progress if c.rate is None else float(self.at(t, (progress,)).at_start(c.rate))
            if prop == N.P.Rotation:
                raise _Unknown
            a, b = read(c.start, self.at(start)), read(c.end, self.at(t))
            return a + (b - a) * shaped
        if c.kind == "expr":
            return read(c.expr, self.at(t, (t - start,)))
        if c.kind == "progress":
            n = c.prop.components
            now = self.at(start)
            current = tuple(now._held(node, prop, j, [x for x in clips if not x.additive], c) for j in range(n))
            return read(c.expr, self.at(t, (progress, *current, t - start)))
        if c.kind == "spring":  # where it goes
            return read(c.end, self.at(t))
        raise _Unknown


def _camera_path(order) -> list[N.Node]:
    """The first camera and the groups over it, from the outermost."""
    at, path = next((i for i, (n, _) in enumerate(order) if isinstance(n, N.Camera)), -1), []
    while at >= 0:
        node, at = order[at]
        path.append(node)
    return path[::-1]


def _views(order, frames) -> list[tuple[np.ndarray, np.ndarray | None, float, bool]]:
    """How the first camera stands at instants spread evenly over the shot, its start first: its turn, its place where that is
    known, half of its picture's height and whether that is wide by itself (a parallel view); without those that the authored
    values do not give."""
    path = _camera_path(order)
    if not path:
        return []
    out, times = [], [0.0]
    for t in times:
        then = _Then(t, frames)
        turn, whole = np.eye(3), np.eye(4)
        try:
            for node in path:
                turn = turn @ then.linear(node)
        except (_Unknown, RecursionError, TypeError, KeyError):
            turn = np.full((3, 3), np.nan)
        try:
            for node in path:
                whole = whole @ then.placed(node)
            wide = path[-1].projection == fb.Projection.Orthographic
            half = float(then.component(path[-1], N.P.OrthoHeight, 0)) / 2 if wide else math.tan(float(then.component(path[-1], N.P.VerticalFov, 0)) / 2)
        except (_Unknown, RecursionError, TypeError, KeyError):
            whole, half, wide = None, 0.0, False
        if t == 0 and then.moves:
            with contextlib.suppress(_Unknown):
                if (whole_shot := frames()[1]) > 0:
                    times += [whole_shot * k / LOOKS for k in range(1, LOOKS)]  # met by this very loop
        if np.isfinite(turn).all():
            out.append((turn, whole if whole is not None and np.isfinite(whole).all() else None, half, wide))
    return out


def _side(turn: np.ndarray) -> tuple[float, float]:
    """Where a camera stands, seen from what it looks at: the angle round the vertical, from +X towards +Y, and the one above
    the ground. One that looks straight up or down stands where the bottom of its picture is."""
    with np.errstate(all="ignore"):
        up, back = (turn[:, k] / np.sqrt(turn[:, k] @ turn[:, k]) for k in (1, 2))
    if not np.isfinite([up, back]).all():
        up, back = np.eye(3)[1:]
    x, y, z = back
    height = math.atan2(z, math.hypot(x, y))
    if math.hypot(x, y) < .2:
        x, y = -up[:2] if z > 0 else up[:2]
    return math.atan2(y, x), height


def _turn(views: list) -> tuple[float, float]:
    """The middle of the camera's places over the shot, round the vertical and above the ground: the mean of the ways to it,
    each for as long as it stands there, the first counting a little more. So a cut to the other side for a moment turns
    little, and a full turn, which has no middle, leaves the first view's. By whole steps from that."""
    if not views:
        return _side(np.eye(3))
    sides = [_side(turn) for turn, *_ in views]
    first = sides[0][0]
    x = FIRST + sum(math.cos(a - first) for a, _ in sides) / len(sides)
    y = sum(math.sin(a - first) for a, _ in sides) / len(sides)
    off = math.atan2(y, x) if math.hypot(x, y) > 1e-9 else 0.0
    return first + STEP * round(off / STEP), sum(h for _, h in sides) / len(sides)


# -- what may not shut a lamp out ---------------------------------------------------------------------------------------

OPEN = .5  # how much of what the camera sees a lamp must reach
LARGE = .5  # how large a thing is whose shadow may go for that, as a share of all that the camera sees
ACROSS, DOWN, MOST = 32, 18, 300  # parts of the picture that are asked, and places in all
FEW = 600  # places that a mesh has at least


class _Seen:
    """What the camera sees as the scene starts, from where it first, midway and last stands."""

    def __init__(self, order, views: list) -> None:
        self.things = _things(order)
        eyes = [v for v in (views[0], views[len(views) // 2], views[-1]) if v[1] is not None] if views else []
        self.points, self.whose = _seen_places(self.things, eyes) if self.things else (np.zeros((0, 3)), np.zeros(0, int))
        self.size = np.linalg.norm(np.ptp(self.points, axis=0)) if len(self.points) else 0.0
        self.boxes = [(corners.min(axis=0, initial=math.inf), corners.max(axis=0, initial=-math.inf)) for _, corners, _ in self.things]

    def shuts_out(self, way: np.ndarray) -> tuple[N.Node, ...]:
        """The surfaces that throw no shadow of the lamp from `way`: where it reaches less than half of what the camera sees,
        the large ones that it meets first, all of them, and what it meets next where that is not enough. So a sky on a ball,
        a room's walls and its ceiling let it in, each of them, and a table in the room, a tree or a crowd keeps its shadow."""
        x = np.cross(way, (0.0, 0.0, 1.0) if abs(way[2]) < .9 else (1.0, 0.0, 0.0))
        x /= np.sqrt(x @ x)
        frame = np.stack([x, np.cross(way, x), way])  # across the light, and towards the lamp

        def behind(at: np.ndarray, k: int) -> np.ndarray:
            (_, corners, sides), (low, high) = self.things[k], self.boxes[k]
            at = at @ frame.T
            middle, half = frame @ (low + high) / 2, np.abs(frame) @ (high - low) / 2  # its box as the lamp sees it, or more
            asked = (np.abs(at[:, :2] - middle[:2]) <= half[:2]).all(axis=1) & (at[:, 2] < middle[2] + half[2])
            out = np.zeros(len(at), bool)
            if not asked.any():
                return out
            if len(sides) > DENSE:
                out[asked] = _behind_dense(at[asked], corners[::len(corners) // DENSE + 1] @ frame.T)
            else:
                out[asked] = _behind(at[asked], corners @ frame.T, sides)
            return out
        return self._let_in(behind)

    def shut_in(self, place: np.ndarray) -> tuple[N.Node, ...]:
        """`shuts_out` of a lamp that stands at `place`, with whatever small thing it stands in: a globe, a shade, a softbox."""
        def behind(at: np.ndarray, k: int) -> np.ndarray:
            _, corners, sides = self.things[k]
            return _between(at, place, corners, sides) if len(sides) <= DENSE else np.zeros(len(at), bool)
        round_it = [node for (node, *_), (low, high) in zip(self.things, self.boxes)
                    if (low <= place).all() and (place <= high).all() and np.linalg.norm(high - low) < LARGE * self.size]
        return (*round_it, *(n for n in self._let_in(behind) if not any(n is m for m in round_it)))

    def _let_in(self, behind: Callable[[np.ndarray, int], np.ndarray]) -> tuple[N.Node, ...]:
        """By `behind`, whether the thing of a number lies between each of some places and the lamp."""
        large = [k for k, ((node, *_), (low, high)) in enumerate(zip(self.things, self.boxes))
                 if node.casts_shadows and np.isfinite([low, high]).all() and np.linalg.norm(high - low) >= LARGE * self.size]
        shut = {k: behind(self.points, k) & (self.whose != k) for k in large} if len(self.points) else {}
        gone = []
        while shut and np.any(list(shut.values()), axis=0).mean() > 1 - OPEN:
            first = []
            for k in shut:
                own = _places_on(*self.things[k][1:], 60)
                if not (under := [behind(own, j) for j in shut if j != k]) or np.any(under, axis=0).mean() < .5:
                    first.append(k)
            for k in first or [max(shut, key=lambda k: shut[k].mean())]:
                del shut[k]
                gone.append(k)
        return tuple(self.things[k][0] for k in sorted(gone))


def _things(order) -> list[tuple[N.Surface, np.ndarray, np.ndarray]]:
    """The surfaces that light falls on as the scene starts, each with its corners in the world and its triangles; without
    those that the authored values do not place, and what is copied."""
    start, places, domains, copied, out = _Start(), [], [], [], []
    for n, parent in order:
        domains.append(n.domain or (domains[parent] if parent >= 0 else 0))
        copied.append(isinstance(n, Copies) or (parent >= 0 and copied[parent]))
        try:
            place = start.placed(n) if parent < 0 else _in(places[parent], start.placed(n))
        except (_Unknown, RecursionError, TypeError):
            place = None
        places.append(place)
        if place is None or copied[-1] or not isinstance(n, N.Surface) or domains[-1] == fb.RadiometricDomain.DisplayReferred:
            continue
        try:
            corners, sides = (n.mesh[0].reshape(-1, 3), n.mesh[1].reshape(-1, 3)) if n.mesh is not None else _grid(n, 16)
        except (_Unknown, RecursionError):
            continue
        with np.errstate(all="ignore"):
            out.append((n, corners @ place[:3, :3].T + place[:3, 3], np.asarray(sides, np.int64)))
    return out


def _places_on(corners: np.ndarray, sides: np.ndarray, most: int) -> np.ndarray:
    """Places spread over a mesh: a wall of two triangles has as many as a ball of many."""
    three = corners[sides[::len(sides) // most + 1]]
    n = math.ceil(math.sqrt(min(most, FEW) / len(three))) if len(three) else 1  # each triangle in n * n alike
    i, j = (v.ravel() for v in np.mgrid[:n, :n])
    up = i + j < n
    a, b = (np.where(up, 3 * k + 1, 3 * (n - k) - 1) / (3 * n) for k in (i, j))
    return np.einsum("ks,tsc->tkc", np.stack([1 - a - b, a, b], axis=1), three).reshape(-1, 3)


def _seen_places(things: list, eyes: list) -> tuple[np.ndarray, np.ndarray]:
    """The nearest place in each part of the picture from each of `eyes`, and which of `things` it is on; where nothing is
    seen, or no eye is known, places on all of them."""
    middles = [_places_on(corners, sides, 20000) for _, corners, sides in things]
    at = np.concatenate(middles)
    whose = np.repeat(np.arange(len(things)), [len(m) for m in middles])
    good = np.isfinite(at).all(axis=1)
    at, whose = at[good], whose[good]
    picked = []
    for _, place, half, wide in eyes:
        back = np.linalg.pinv(place)
        own = at @ back[:3, :3].T + back[:3, 3]
        inside = np.flatnonzero(_in_picture(own, half, wide))
        if not len(inside):
            continue
        own = own[inside]
        tall = np.full(len(own), half) if wide else -own[:, 2] * half
        cell = (np.clip((own[:, 0] / (tall * 16 / 9) + 1) / 2 * ACROSS, 0, ACROSS - 1).astype(int)
                + ACROSS * np.clip((own[:, 1] / tall + 1) / 2 * DOWN, 0, DOWN - 1).astype(int))
        by = np.lexsort((-own[:, 2], cell))
        first = np.r_[True, np.diff(cell[by]) > 0]
        picked.append(inside[by[first]])
    chosen = np.concatenate(picked) if picked else np.arange(len(at))
    chosen = chosen[np.linspace(0, len(chosen) - 1, min(len(chosen), MOST)).astype(int)] if len(chosen) else chosen
    return at[chosen], whose[chosen]


DENSE = 100_000  # triangles from which a mesh is as good as its corners


def _behind_dense(at: np.ndarray, corners: np.ndarray) -> np.ndarray:
    """`_behind` of a mesh of so many small triangles that each cell of a grid over it has corners, where it has anything."""
    low, high = corners[:, :2].min(axis=0), corners[:, :2].max(axis=0)
    size, cells = np.maximum(high - low, 1e-300), int(math.sqrt(len(corners) / 12)) + 1
    cell = np.clip((corners[:, :2] - low) / size * cells, 0, cells - 1).astype(int)
    nearest = np.full(cells * cells, -math.inf)
    by = np.argsort(corners[:, 2])
    nearest[(cell[:, 0] * cells + cell[:, 1])[by]] = corners[by, 2]  # the last written to a cell is the nearest
    own = np.floor((at[:, :2] - low) / size * cells).astype(int)
    inside = ((own >= 0) & (own < cells)).all(axis=1)
    own = np.clip(own, 0, cells - 1)
    return inside & (nearest[own[:, 0] * cells + own[:, 1]] > at[:, 2])


@np.errstate(all="ignore")
def _between(at: np.ndarray, place: np.ndarray, corners: np.ndarray, sides: np.ndarray) -> np.ndarray:
    """Of points, whether a triangle lies between each and `place`."""
    out, to = np.zeros(len(at), bool), at - place
    for some in np.array_split(sides, len(sides) // 4096 + 1):
        a, b, c = (corners[some[:, k]] - place for k in range(3))
        # A ray from the lamp goes through a triangle where it has all three sides on the same hand; it does so at `far` of its way.
        hands = np.stack([to @ np.cross(u, v).T for u, v in ((a, b), (b, c), (c, a))])
        across = np.cross(b - a, c - a)
        far = np.einsum("ts,ts->t", a, across) / (to @ across.T)
        out |= (((hands >= 0).all(axis=0) | (hands <= 0).all(axis=0)) & (far > 1e-4) & (far < 1 - 1e-4)).any(axis=1)
    return out


@np.errstate(all="ignore")
def _behind(at: np.ndarray, corners: np.ndarray, sides: np.ndarray) -> np.ndarray:
    """Of points, whether a triangle lies between each and the lamp; all as seen along the light: across, across, towards it."""
    out = np.zeros(len(at), bool)
    if not len(sides):
        return out
    x, y = (corners[:, k][sides] for k in range(2))
    first, last, low, high = x.min(axis=1), x.max(axis=1), y.min(axis=1), y.max(axis=1)
    slack = 1e-4 * float(np.ptp(corners[:, 2]) + np.ptp(corners[:, 0]))
    # By where they begin, the small ones and the large ones apart, so that a point is held against few.
    wide = last - first
    large = wide > 8 * float(np.median(wide))
    for some in (np.flatnonzero(~large), np.flatnonzero(large)):
        if not len(some):
            continue
        some = some[np.argsort(first[some])]
        begins, most = first[some], float(wide[some].max())
        for k in np.flatnonzero(~out):
            px, py, pz = at[k]
            near = some[np.searchsorted(begins, px - most):np.searchsorted(begins, px, "right")]
            near = near[(last[near] >= px) & (low[near] <= py) & (high[near] >= py)]
            if len(near):
                a, b, c = corners[sides[near].T]
                area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
                u = ((b[:, 0] - px) * (c[:, 1] - py) - (b[:, 1] - py) * (c[:, 0] - px)) / area
                v = ((c[:, 0] - px) * (a[:, 1] - py) - (c[:, 1] - py) * (a[:, 0] - px)) / area
                w = 1 - u - v
                out[k] = ((u >= 0) & (v >= 0) & (w >= 0) & (u * a[:, 2] + v * b[:, 2] + w * c[:, 2] > pz + slack)).any()
    return out
