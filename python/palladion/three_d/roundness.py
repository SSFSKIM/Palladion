"""How finely round things are cut into sides, once it is known what they are seen by (C5).

A solid is made before anything is known of the camera, for a 4K picture eight units high (`shapes.sides_for`). In a scene of
metres the camera stands much nearer, and a cup or a lamp post would show its corners. So as the scene is compiled each
round thing that is seen from near is made again with the sides that it needs: by the shortest way from it to where the camera
stands on its course. Of one that moves, that is not known, and it is taken to come as near as what the camera looks at. None is
made coarser than it was."""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import Copies, Surface
from palladion.core.lighting import _Start, _Unknown
from palladion.mobject.values import fold, is_expr

from . import shapes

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
    placed, boxes = _Placed(), {}
    for n, copied in found:
        r = n.rounder
        # What is larger is seen a part at a time.
        pixels = min(_pixels(n, r, copied, seen, placed, boxes), shapes.PICTURE / 2) if _ENOUGH * r.made < shapes.PICTURE / 2 else 0.0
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
    from .camera import Camera
    from .course import Course

    camera = scene.__dict__.get("_camera_handle")
    if camera is None:
        camera, poses = None, [Camera()._pose(lambda t: fold(t.base))]
    else:
        s = camera._pose(camera._stated_base)
        poses, moves = [s], camera._own_moves()
        if moves:
            moves, _ = camera._by_start(moves)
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


class _Placed(dict):
    """By the id of a node: its transform into the scene as the film starts, None where that is not known, and whether it moves."""

    def __init__(self):
        super().__init__()
        self.start = _Start()

    def of(self, node) -> tuple:
        chain = []
        while node is not None and id(node) not in self:
            chain.append(node)
            node = node.parent
        whole, moves = (np.eye(4), False) if node is None else self[id(node)]
        start = self.start
        for n in reversed(chain):
            moves = moves or bool(n.clips("translation") or n.clips("rotation") or n.clips("angle")) or any(
                is_expr(v) for name in ("translation", "rotation") for v in n.base(name))
            try:
                whole = None if whole is None else whole @ start.placed(n)
            except _Unknown:
                whole = None
            self[id(n)] = whole, moves
        return whole, moves


def _pixels(n, r: Rounder, copied: bool, seen: _Seen, placed: _Placed, boxes: dict) -> float:
    """The most pixels that the radius of `n` takes."""
    whole, moves = placed.of(n)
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
