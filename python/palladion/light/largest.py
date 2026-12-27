"""How large lit things are seen at their largest in a film: how fine their brush marks have to be.

The script knows where its plays leave a thing and the camera's frame (`light._look`). It doesn't know what grows in the middle of
a play, and goes back, nor a thing or a frame that follows a value. All that is known once every clip is written: how large a thing
is and how near the camera are then looked at together, at instants all over the film (`_instants`). A view of the scene that is an
object in it (`P.View`) shows a thing once more, as large as that enlarges it."""

from __future__ import annotations

from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.ink import Unread, _Over
from palladion.mobject import inset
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

    view, ways, insets = compiler.s.__dict__.get("_view"), {id(node): _way(node) for node, *_ in things}, _insets(compiler)
    varies = any(map(_varies, {id(n): n for way in (*ways.values(), *(w or () for i in insets for w in (i.way, i.window)), [] if view is None else [view]) for n in way}.values()))
    if not varies and not insets:
        return None
    film, when, areas = _Frames(compiler), _When(X.param()), {}
    try:
        over = _Over([_instants(film._solve()) * (compiler.core.frame / FLICKS_PER_SECOND)], {}) if varies else None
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

    def most(seen) -> float:
        seen = np.asarray(seen, dtype=float)
        return float(np.max(seen, initial=0.0, where=np.isfinite(seen)))

    camera = near ** 2 if view is None or (a := area(view)) is None else a
    for i, one in enumerate(insets):
        shown, sees = product(one.way, one.area), product(one.window or (), one.sees)
        shown = (one.area * _begins(one.way) if shown is None else shown) * (1.0 if is_held(one.way[0]) else camera)
        with np.errstate(divide="ignore", invalid="ignore"):
            insets[i] = one._replace(area=shown / np.float64(one.sees * _begins(one.window) if sees is None else sees) * (camera if one.window is None else 1.0))
    out = []
    for node, own, long in things:
        seen, held = product(ways[id(node)], own ** 2), is_held(node)
        seen = long ** 2 if seen is None else seen
        again = [most(seen * i.area) if i.live else most(seen) * most(i.area) for i in insets if i.shows(ways[id(node)], held)]
        out.append(max(most(seen * (1.0 if held else camera)), *again, 0.0) ** .5)
    return out


def _way(node) -> list:
    """It, and all that holds it in the scene."""
    way = []
    while node is not None and not is_scene(node):
        way.append(node)
        node = node.parent
    return way


class _Inset(NamedTuple):
    """A view of the scene in it: its `way`, from the node that it is drawn on upwards, and how large an `area` its picture has in that one; the way of the `window` whose box it
    shows, and how large an area it `sees` in the coordinates of that, or of the frame without one (None). `live`: whether it shows the moment that it is seen at."""

    way: list
    area: float
    window: list | None
    sees: float
    live: bool
    shows: Callable


def _insets(compiler) -> list[_Inset]:
    """Those that show what is drawn, in the scene's own camera or as a window has it."""
    root, out = compiler.core.root, []
    for shown in inset.views(root):
        seeing, paint, on = shown.seeing, shown.parent, shown.parent.parent
        use = getattr(on, "fill_paint", None)
        if use is None or use.node is not paint or seeing.camera is not None and seeing.camera is not compiler.s.__dict__.get("_camera_handle"):
            continue
        a, b, c, d, *_ = use.placed(on)
        wide, high = map(float, compiler.core.frame_size)
        window = None if seeing.window is None else _way(seeing.window.node)
        if window is not None:
            high, begins = _first([inset._framed(seeing, seeing.window)[2]]), _begins(window)
            if high is None or not begins > 0:  # it follows what nobody knows yet, or grows out of nothing
                continue
            high = float(high[0]) / begins ** .5
        stage = shown.shown_by._stage()
        room = root if stage is None else stage.node
        only, but = (None if some is None else {id(n) for n in inset._nodes(compiler, some, root, room)} for some in (seeing.only, seeing.exclude))
        if stage is not None and only is None:
            only = {id(room)}

        def shows(way: list, held: bool, only=only, but=but) -> bool:
            return not any(id(n) in but for n in way) and (not held if only is None else any(id(n) in only for n in way))

        out.append(_Inset(_way(on), abs(a * d - b * c), window, high ** 2 * seeing.ratio, shown.live, shows))
    return out


def _begins(way: list) -> float:
    """By how much areas are larger in what some nodes hold than in the scene, as the film begins; 1 where that isn't known."""
    sizes = [_first(n.base("scale")[:2]) for n in way]
    return 1.0 if any(v is None for v in sizes) else float(np.prod([abs(v[0] * v[1]) * _faces(n) for v, n in zip(sizes, way)]))


def _first(values) -> np.ndarray | None:
    try:
        out = inset._at_first(values)
    except (NotImplementedError, ValueError, DiagnosticError):
        return None
    return out if np.isfinite(out).all() else None


def _faces(node) -> float:
    """How much of an area in a node is seen of it as it is turned: all, where that varies, for it may come to face the viewer."""
    turned = node.base("rotation")
    return 1.0 if node.clips("rotation") or any(map(is_expr, turned)) else abs(float(quaternion_matrix(turned)[2, 2]))
