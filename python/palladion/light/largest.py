"""How large lit things are seen at their largest in a film: how fine their brush marks have to be.

The script knows where its plays leave a thing and the camera's frame (`light._look`). It doesn't know what grows in the middle of
a play, and goes back, nor a thing or a frame that follows a value. All that is known once every clip is written: how large a thing
is and how near the camera are then looked at together, at instants all over the film (`_instants`)."""

from __future__ import annotations

from typing import Sequence

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.layout.ink import Unread, _Over
from palladion.mobject.frame import quaternion_matrix
from palladion.mobject.in_frame import is_held
from palladion.mobject.values import is_expr
from palladion.rig.reads import is_scene

_EVEN = 512  # so many instants lie evenly over a film, for what goes by the time itself
_WITHIN = .25, .5, .75  # and these between two at which a play begins or ends


def _varies(node) -> bool:
    return bool(node.clips("scale")) or any(map(is_expr, node.base("scale")[:2]))


def _instants(solved) -> np.ndarray:
    """In frames: where plays begin and end, the last frame before each, and some between them."""
    end = solved.frames
    ends = np.unique([0, end, *(f for span in solved.intervals for f in span if 0 < f < end)])
    within = [ends[:-1] + np.rint(np.diff(ends) * s) for s in _WITHIN]
    return np.unique(np.concatenate([ends, ends[1:] - 1, *within, np.rint(np.linspace(0, end, _EVEN))]))


def largest(compiler, things: Sequence[tuple], near: float) -> list[float] | None:
    """The largest that each of `things` is seen in the film, a length in the scene times how near the camera is then: 1 as it stands
    first, 2 where it shows half as much. Of each its node, how long it is in the node's own coordinates, and how long in the scene
    where that can't be known. `near`: how near the camera is where that can't be. None: nothing of theirs varies."""
    from palladion.plot._area_edge import _Frames  # which imports half the library
    from palladion.timeline.moments import _When

    view, ways = compiler.s.__dict__.get("_view"), {}
    for node, *_ in things:
        way = ways[id(node)] = []
        while node is not None and not is_scene(node):
            way.append(node)
            node = node.parent
    if not any(map(_varies, {id(n): n for n in (*(n for way in ways.values() for n in way), *([] if view is None else [view]))}.values())):
        return None
    film, when, areas = _Frames(compiler), _When(X.param()), {}
    try:
        over = _Over([_instants(film._solve()) * (compiler.core.frame / FLICKS_PER_SECOND)], {})
    except Unread:  # nobody is there to say when what plays
        return None

    def area(node):
        """By how much areas in a node are larger than around it, at each instant; None where that can't be known."""
        if id(node) not in areas:
            try:
                size = [over.value(film.property(node, "scale", k, when), None) if _varies(node) else float(node.base("scale")[k]) for k in (0, 1)]
                areas[id(node)] = abs(size[0] * size[1]) * _faces(node)
            except (Unread, NotImplementedError, RecursionError):
                areas[id(node)] = None
        return areas[id(node)]

    def product(way, first):
        for node in way:
            if (a := area(node)) is None:
                return None
            first = first * a
        return first

    camera = near ** 2 if view is None or (a := area(view)) is None else a
    out = []
    for node, own, long in things:
        seen = product(ways[id(node)], own ** 2)
        seen = np.asarray((long ** 2 if seen is None else seen) * (1.0 if is_held(node) else camera), dtype=float)
        out.append(float(np.max(seen, initial=0.0, where=np.isfinite(seen))) ** .5)
    return out


def _faces(node) -> float:
    """How much of an area in a node is seen of it as it is turned: all, where that varies, for it may come to face the viewer."""
    turned = node.base("rotation")
    return 1.0 if node.clips("rotation") or any(map(is_expr, turned)) else abs(float(quaternion_matrix(turned)[2, 2]))
