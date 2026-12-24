"""Grain (C2; package.fbs LinearGradient, Edge): the picture whose light breaks up a soft edge or the ways between a gradient's
colours, `P.LinearGradient(a, b, grain=.5)`, and how it lies on a shape."""

from __future__ import annotations

import functools

import numpy as np

from palladion.core import ImagePaint, PaintUse
from palladion.core.nodes import _Gradient
from palladion.expr import Expr

from . import node as _paint

# The picture's side in pixels, and what a pixel of it is in the scene, a little more than one of a film's.
_SIDE, _PIXEL = 512, .0085


@functools.cache
def grains() -> np.ndarray:
    """The picture a grain is taken from: clumps of two sizes, as many of each brightness, going on past its sides."""
    rng = np.random.Generator(np.random.PCG64(20))
    out = np.zeros((_SIDE, _SIDE))
    for much, times in ((1.0, 1), (.45, 4)):
        z = rng.random((_SIDE, _SIDE)) - .5
        for _ in range(times):  # each a small blur round the corner
            for axis in (0, 1):
                z = (np.roll(z, 1, axis) + 2 * z + np.roll(z, -1, axis)) / 4
        out += much * z / z.std()
    rank = np.empty(out.size, np.int64)
    rank[np.argsort(out, axis=None, kind="stable")] = np.arange(out.size)
    value = (rank.reshape(out.shape) * 256 // out.size).astype(np.uint8)
    pixels = np.dstack([value, value, value, np.full_like(value, 255)])
    pixels.setflags(write=False)
    return pixels


def ever(node, prop: str) -> bool:
    """Whether this number of `node` is ever another than 0."""
    v = node.base(prop)
    v = v[0] if isinstance(v, tuple) else v
    return bool(node.clips(prop)) or isinstance(v, Expr) or v != 0


def use(node, place) -> PaintUse:
    """The grain on `node`, a node of its own; `place` takes the scene to the node's own coordinates."""
    side = _SIDE * _PIXEL
    node.add(picture := ImagePaint(grains(), wrap=("repeat", "repeat"), type_name="Grain"))
    return PaintUse(picture, _paint._through(place, (side, 0.0, 0.0, side, 0.0, 0.0)), "user")


def nodes(*roots) -> list:
    """These and all below them."""
    out, stack = [], list(roots)
    while stack:
        out.append(n := stack.pop())
        stack.extend(n.children)
    return out


def _in_scene(node) -> tuple:
    """Where the scene lies for `node` before the timeline, or where that follows a value how large it is alone."""
    try:
        return _paint._inverse(_paint._scene_from_local(node))
    except (NotImplementedError, ValueError):
        pass
    try:
        return _paint._inverse(_paint._scene_from_local(node, placed=False))
    except (NotImplementedError, ValueError):
        return (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def settle(core) -> None:
    """Gives each gradient that ever has a grain its picture, as the package is written."""
    from .gradients import Gradient

    if not Gradient.grainy:
        return
    for node in nodes(core.root):
        for part in _paint.PARTS:
            paint = _paint.paint_of(node, part)
            if paint is not None and isinstance(paint.node, _Gradient) and paint.node.grain is None and ever(paint.node, "strength"):
                paint.node.grain = use(node, _in_scene(node))
