"""How finely round things are cut into sides, once it is known what they are seen by (C5).

A solid is made before anything is known of the camera, for a 4K picture eight units high (`shapes.sides_for`). In a scene of
metres the camera stands much nearer, and a cup or a lamp post would show its corners. So as the scene is compiled each
round thing that is seen from near is made again with the sides that it needs: by the shortest way from it to where the camera
stands on its course. Of one that moves, that is not known, and it is taken to come as near as what the camera looks at. One that
grows, or is copied in several sizes, is cut for the largest that it is. None is made coarser than it was."""

from __future__ import annotations

import functools
import math
from collections.abc import Callable
from dataclasses import dataclass
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import Copies, Surface, lighting
from palladion.core.default_light import _Then
from palladion.core.lighting import _Start, _Unknown
from palladion.core.reach import interval_frames
from palladion.core.tables import NUMBER, ROW
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.ink import _Over
from palladion.mobject.values import fold, is_expr

from . import shapes
from .clear import closed_again

ANY = [False]  # whether a round thing was made, so that a scene without one is not looked through
_ENOUGH = 2.0  # times nearer than it was made for: then its outline is a fifth of a pixel of 4K from round, which nobody sees
_SHARES = 0.25, 0.5, 0.75  # of a move of the camera's, looked at beside its end
_LEANS = math.sqrt(3)  # how much longer than its three sides say the diagonal of a leant box can be
_MOMENTS = 64  # of the film, for a camera whose place follows the time


@dataclass(frozen=True)
class Rounder:
    """Of a surface (`Surface.rounder`): how it is made again."""

    radius: float  # of what is round, in its own space
    made: float  # the pixels of that radius it was made for
    again: Callable  # (its node, how many pixels a unit of its own space takes)
    axes: tuple = (0, 1, 2)  # those of its own space that are across what is round


def rounded(node: Surface, radius: float, world: float | None, again: Callable, axes: tuple = (0, 1, 2)) -> None:
    """Says how `node` is made again. `world`: the radius it was made for, None where it follows a value and is `shapes.LIVE_SIDES`."""
    made = shapes.OUTLINE_ERROR / (1 - math.cos(math.pi / shapes.LIVE_SIDES)) if world is None else world * shapes.PIXELS_PER_UNIT
    node.rounder, ANY[0] = Rounder(float(radius), float(made), again, axes), True


def remeshed(make: Callable, ways: Callable | None = None) -> Callable:
    """`Rounder.again` of a mesh: `make(pixels a unit)` is its shape, and `ways(shape)` the node's `tangents` of it."""
    def again(node, pixels):
        shape = make(pixels)
        node.mesh = shape.mesh
        if node.uvs is not None:
            node.uvs = shape.uvs
        if node.tangents is not None:
            node.tangents = ways(shape)
        if node.clear is not None:
            closed_again(node)
    return again


def refine(compiler) -> None:
    """Makes the round things of the scene again that are seen from nearer than they were made for."""
    if not ANY[0]:
        return
    found, stack = [], [(compiler.core.root, False)]
    while stack:
        n, copied = stack.pop()
        if isinstance(n, Surface) and n.rounder is not None and n.values is None and n.colors is None:
            found.append((n, copied))
        copied = copied or isinstance(n, Copies)
        stack.extend((c, copied) for c in n.children)
    seen = _seen_from(compiler.s) if found else None
    if seen is None:
        return
    needs, placed, boxes = [], _Placed(compiler), {}
    token = lighting.WRITTEN.set(placed.written)
    try:
        for n, copied in found:
            r = n.rounder
            # What is larger is seen a part at a time.
            needs.append(min(_pixels(n, r, copied, seen, placed, boxes), shapes.PICTURE / 2) if _ENOUGH * r.made < shapes.PICTURE / 2 else 0.0)
    finally:
        lighting.WRITTEN.reset(token)
    for (n, _), pixels in zip(found, needs, strict=True):
        r = n.rounder
        if pixels > _ENOUGH * r.made:
            try:
                r.again(n, pixels / r.radius)
            except ValueError:  # a drawn outline whose finer points can't be filled: as it was made
                pass


class _Seen(NamedTuple):
    eyes: np.ndarray  # n x 3
    pixels: np.ndarray  # of a unit one unit ahead, in a 4K picture
    ahead: np.ndarray  # how far away what it looks at is


def _seen_from(scene) -> _Seen | None:
    """Where the camera of `scene` stands on its course, None where no place of it is known."""
    from .camera import Camera, _as_they_start
    from .course import Course

    camera = scene.__dict__.get("_camera_handle")
    if camera is None:
        camera, poses = None, [Camera()._pose(lambda t: fold(t.base))]
    else:
        s = camera._pose(camera._levelled_base)
        poses, (moves, _) = [s], _as_they_start(camera._own_moves(), scene)
        course = Course(camera, s, moves, None)
        for m in moves:
            poses += [course._step(s, m, float(m.rate_func(k))) for k in _SHARES]
            s = course._step(s, m, float(m.rate_func(1.0)))
            poses.append(s)
    rows = []
    for s in poses:
        of = [fold(v) for v in (*s.stands, s.fov, s.distance)]
        if any(map(is_expr, of)):
            rows += _over_the_film(of, camera)
        else:
            rows.append([float(v) for v in of])
    a = np.array(rows).reshape(-1, 5)
    a = a[np.isfinite(a).all(1) & (a[:, 3] > 0) & (a[:, 3] < math.pi)]
    return _Seen(a[:, :3], 0.5 * shapes.PICTURE / np.tan(0.5 * a[:, 3]), np.abs(a[:, 4])) if len(a) else None


def _over_the_film(values: list, camera) -> list:
    """`values` at moments of the film, or as it starts, or none where they are known only as it plays."""
    from .place import over_time

    times = camera._times()
    times = times[np.unique(np.linspace(0, len(times) - 1, _MOMENTS).astype(int))]
    got = over_time([X.lift(v) for v in values], times, camera._animated())
    if got is not None:
        return got.tolist()
    try:
        start = _Start()
        return [[float(start.at_start(v)) if is_expr(v) else float(v) for v in values]]
    except _Unknown:
        return []


class _Largest(_Start):
    """Where things stand as the film starts, each in the greatest size that it has in it."""

    def __init__(self, compiler):
        super().__init__()
        self.compiler, self.sizes = compiler, {}

    @functools.cached_property
    def film(self) -> tuple[dict, float]:
        """When each interval is, by its id, and how long the film is, in seconds."""
        from palladion.timeline.solve import SolverMissing

        c = self.compiler
        if c.core.timeline is None:
            return {}, 0.0
        try:
            spans, end = interval_frames(c.core, c.table_frames, c.known_frames)
        except (DiagnosticError, SolverMissing) as e:  # which the build says
            raise _Unknown from e
        rate = float(c.core.frame_rate)
        return {k: (a / rate, b / rate) for k, (a, b) in spans.items()}, end / rate

    def then(self, t: float) -> _Then:
        return _Then(t, lambda: self.film)

    def moments(self) -> np.ndarray:
        return np.linspace(0, self.film[1], 9)

    @staticmethod
    def changes(node) -> bool:
        return bool(node.clips("scale")) or any(map(is_expr, node.base("scale")))

    def component(self, node, prop: int, k: int) -> np.float64:
        if prop != Surface.scale.pid or not self.changes(node):
            return super().component(node, prop, k)
        if id(node) not in self.sizes:
            times = {0.0, *(self.moments() if any(map(is_expr, node.base("scale"))) else ())}
            for a, b in (self.film[0].get(id(c.interval), (0.0, 0.0)) for c in node.clips("scale")):
                times.update(a + (b - a) * s for s in (0.0, *_SHARES, 1.0))
            got = []
            for t in sorted(times):
                try:
                    got.append([float(self.then(t).component(node, prop, j)) for j in range(3)])
                except (_Unknown, RecursionError):
                    continue
            a = np.array(got).reshape(-1, 3)
            a = a[np.isfinite(a).all(1)]
            self.sizes[id(node)] = a[np.abs(a).argmax(0), range(3)] if len(a) else None
        if (size := self.sizes[id(node)]) is None:
            raise _Unknown
        return np.float64(size[k])

    def of_copies(self, copies: Copies) -> np.ndarray:
        """The greatest size that any of the copies has along each axis."""
        t, out = copies.table, np.ones(3)
        c = next((c for c in t.columns if c.name == copies.by["size"]), None)
        if c is None:
            return out
        if c.values is not None or c.formula is None:
            a = c.values if c.values is not None else np.vstack([s.values[c.name] for s in t.samples])
            return out * np.nanmax(np.abs(a), 0)
        most, times = np.zeros(c.width), [0.0]
        for s in times:
            rows = _Sizes(self, t, s)
            try:
                with np.errstate(all="ignore"):
                    a = np.stack([np.broadcast_to(np.abs(rows.value(e, None)), t.rows) for e in c.formula], 1)
                if s == 0 and rows.changes:
                    times += list(self.moments()[1:])
            except (_Unknown, RecursionError, NotImplementedError, KeyError):
                continue
            most = np.maximum(most, np.where(np.isfinite(a), a, 0).max(0))
        return out * most if most.any() else out


class _Sizes(_Over):
    """What the rows of a table say at a moment, all at once, by things that are as large as they ever are."""

    def __init__(self, largest: _Largest, table, t: float):
        number = np.arange(table.rows)
        super().__init__([number, number if table.numbers is None else np.asarray(table.numbers)], {})
        self.largest, self.table, self.t, self.changes, self.kept = largest, table, t, False, []

    def value(self, e, frame):
        r = e.owner
        if e.op == Op.Time:
            self.changes = True
            return self.t
        if e.op in X.MOMENTS and (written := lighting.WRITTEN.get()) is not None:
            if id(e) not in self.memo:
                self.kept.append(new := written(e, None))
                self.memo[id(e)] = self.value(new, None)
            return self.memo[id(e)]
        if e.op == Op.Read:
            if r.captured or r.channel not in ("world", "property") or r.frame is not None:
                raise _Unknown
            if r.channel == "world":
                return self.largest.stands(r.node)[r.component % 4, r.component // 4]
            then = self.largest.then(self.t)
            v = then.component(r.node, r.property, r.component)
            self.changes = self.changes or then.moves
            return v
        if e.op == Op.Column:
            if e.args or r.table is not self.table:
                raise _Unknown
            if r.component in (ROW, NUMBER):
                return self.params[r.component == NUMBER]
            c = self.table.columns[r.column]
            if c.formula is not None:
                return self.value(c.formula[r.component], None)
            if c.values is None:
                raise _Unknown
            return c.values[:, r.component]
        return super().value(e, frame)


class _Placed(dict):
    """By the id of a node: its transform into the scene as the film starts, and that with each thing as large as it ever is, None
    where they are not known, and whether it moves."""

    def __init__(self, compiler):
        super().__init__()
        self.start, self.largest = _Start(), _Largest(compiler)
        self.written = None
        if X.moments_made:
            from palladion.timeline.moments import written
            from palladion.timeline.solve import SolverMissing

            def known(e, node, write=written(compiler)):
                try:
                    return write(e, node)
                except (DiagnosticError, SolverMissing) as why:  # which the build says
                    raise _Unknown from why

            self.written = known

    def of(self, node) -> tuple:
        chain = []
        while node is not None and id(node) not in self:
            chain.append(node)
            node = node.parent
        whole, large, moves = (one := np.eye(4), one, False) if node is None else self[id(node)]
        for n in reversed(chain):
            moves = moves or bool(n.clips("translation") or n.clips("rotation") or n.clips("angle")) or any(
                is_expr(v) for name in ("translation", "rotation") for v in n.base(name))
            if isinstance(n, Copies) and n.lies_on:  # it undoes what holds it (`strewn.stand`)
                whole = large = np.eye(4)
            else:
                alike = large is whole and not self.largest.changes(n)
                whole = self._in(whole, self.start, n)
                large = whole if alike else self._in(large, self.largest, n)
            if isinstance(n, Copies) and large is not None:
                large = large @ np.diag([*self.largest.of_copies(n), 1.0])
            self[id(n)] = whole, large, moves
        return whole, large, moves

    @staticmethod
    def _in(above, places, n):
        try:
            return None if above is None else above @ places.placed(n)
        except _Unknown:
            return None


def _pixels(n, r: Rounder, copied: bool, seen: _Seen, placed: _Placed, boxes: dict) -> float:
    """The most pixels that the radius of `n` takes."""
    whole, large, moves = placed.of(n)
    most = _pixels_so(n, r, copied, seen, whole, moves, boxes)
    return most if large is None or large is whole else max(most, _pixels_so(n, r, copied, seen, large, moves, boxes))


def _pixels_so(n, r: Rounder, copied: bool, seen: _Seen, whole, moves: bool, boxes: dict) -> float:
    """Those that it takes where it stands by `whole`."""
    size = r.made / shapes.PIXELS_PER_UNIT
    if known := whole is not None:
        across = np.sqrt((whole[:3, :3] ** 2).sum(0))
        known = math.isfinite(whole.sum()) and across.min() > 0
        size = float(across[list(r.axes)].max()) * r.radius if known else size
    box = _box(n, boxes) if known and not copied else None
    most = 0.0
    if moves or copied or not known or box is None:
        most = float((seen.pixels / np.maximum(seen.ahead, size)).max())
    if box is not None:
        low, high = box
        # First by a ball round it, which is all that most of a crowd are asked.
        ball = whole[:3, :3] @ ((low + high) / 2) + whole[:3, 3]
        away = np.sqrt(((seen.eyes - ball) ** 2).sum(1)) - math.sqrt((((high - low) / 2 * across) ** 2).sum()) * _LEANS
        if (seen.pixels / np.maximum(away, size)).max() * size <= _ENOUGH * r.made or abs(np.linalg.det(whole[:3, :3])) < 1e-12 * across.prod():
            return most * size
        eyes = np.linalg.solve(whole[:3, :3], (seen.eyes - whole[:3, 3]).T).T
        away = np.linalg.norm((eyes - np.clip(eyes, low, high)) @ whole[:3, :3].T, axis=1)
        # From nearer than its own size it fills the picture, which shows a part of it for a moment.
        most = max(most, float((seen.pixels / np.maximum(away, size)).max()))
    return most * size


def _box(n, boxes: dict) -> tuple | None:
    """The two corners of what `n` draws, in its own space, None of a formula's surface that says none."""
    if n.mesh is None:
        return (np.array(n.closed_box[:3]), np.array(n.closed_box[3:])) if n.closed_box else None
    points = n.mesh[0]
    if id(points) not in boxes:
        p = points.reshape(-1, 3)
        boxes[id(points)] = points, p.min(0), p.max(0)
    return boxes[id(points)][1:]
