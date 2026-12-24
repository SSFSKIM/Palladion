"""How a shape ends at its outline (C2; package.fbs Edge): `shape.set_edge(soft=.3)`, softer at one place than at another,
broken up in grain, with colours across it.

`set_edge` writes down on the node of each filled shape of an object how its edge is (`Edged`). As the package is written,
the edge is made of that, for the shape as the script left it. So what copies, moves or animates a shape needs to know nothing
of its edge, and whatever paints the shape, a colour, a gradient, a picture or a lamp's light, ends in the same way."""

from __future__ import annotations

import functools
from dataclasses import dataclass, field, replace

import numpy as np

from palladion.core import Edge, EdgePlace, GradientStop, ImagePaint, PaintUse, Path, StopList
from palladion.core.nodes import Morph
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr
from palladion.mobject.effects import _number, _one_color
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker

from . import node as _paint

# A grain's picture: its side in pixels, and what a pixel of it is in the scene, a little more than one of a film's.
_SIDE, _PIXEL = 512, .0085
_ANY = False  # whether anything was ever given an edge here


@dataclass
class SoftEdge:
    """What `set_edge` gave an object. `soft` and `grain` are trackers: `leaf.edge.soft.animate.set_value(.5)`. `soft` is how
    wide the edge is, or where places are said, what multiplies theirs, 1 as they were said. A copy of the object shares it."""

    soft: ValueTracker
    grain: ValueTracker
    said: dict = field(repr=False)

    def __deepcopy__(self, memo) -> SoftEdge:
        return self


@dataclass(eq=False)
class Edged:
    """How a node's edge is, written on it as `edged`. `place` took its own coordinates to the scene's when that was said, and
    `points` was its outline; `box` is that of all that got the edge with it, there (`_box`)."""

    said: SoftEdge
    place: tuple
    points: object
    box: tuple | None
    places: tuple | None = None  # as (a direction or an object, how soft)

    def under(self, memo: dict) -> Edged:
        """It on a copy that `memo` made: its places are at the objects copied with it, and at the same ones where they weren't."""
        places = self.places and tuple((memo.get(id(at), at) if isinstance(at, Mobject) else at, soft) for at, soft in self.places)
        return replace(self, places=places)

    def now(self, node) -> tuple:
        """The map from the node's own coordinates to the scene's as it was then, by its outline as that is now."""
        points = getattr(node, "points", None)
        if points is self.points or not isinstance(points, np.ndarray) or not isinstance(self.points, np.ndarray) or \
                points.shape != self.points.shape:
            return self.place
        moved = _paint.affine(self.points.reshape(-1, 2), points.reshape(-1, 2))
        return self.place if abs(moved[0] * moved[3] - moved[1] * moved[2]) < 1e-12 else _paint._through(self.place, _paint._inverse(moved))


def edged(h, soft, grain, colors) -> SoftEdge | None:
    """Gives every filled shape of `h` this edge, one for all of them; `soft` None takes it from them."""
    from palladion.light import Lamp

    global _ANY
    shapes = [m for m in h.get_family() if m.node is not None and _paint.takes_gradients(m.node) and not isinstance(m, Lamp)]
    for m in shapes:
        m.node.__dict__.pop("edged", None)
    if soft is None:
        return None
    if not shapes:
        raise NotImplementedError(f"{h!r} has no shapes, and a soft edge is a shape's: blur a text or an image, `set_blur(.05)`, or cut "
                                  "it softly by a layer's `mask=`")
    places = None
    if isinstance(soft, (list, tuple)):
        places = tuple(_place(p) for p in soft)
        if not places:
            raise ValueError("an edge's soft= is a number, or pairs of a place and a number, `[(P.LEFT, 0), (P.DOWN, .3)]`")
    mine = [(m.node, _paint._scene_from_local(m.node, "soft edge", "say it before the object follows")) for m in shapes]
    by_direction, box = places and any(not isinstance(at, Mobject) for at, _ in places), None
    if by_direction or soft is True:
        try:
            box = _box(mine)
        except NotImplementedError:
            if by_direction:
                raise
    if soft is True:
        soft = .15 if box is None else .2 * min((v for v in box[:2] if v > 0), default=.75)
    grain = _number("an edge's grain", grain)
    if not isinstance(grain, Expr) and grain > 1:
        raise ValueError(f"an edge's grain is from 0, none, to 1, all of it, not {grain:g}")
    said = SoftEdge(ValueTracker(1.0 if places else _number("how soft an edge is", soft)), ValueTracker(grain),
                    {"colors": _colors(colors)})
    for node, place in mine:
        node.edged = Edged(said, place, getattr(node, "points", None), box, places)
    _ANY = True
    return said


_FIXED = ("an edge that is soft by a direction on {}, whose outline is not fixed points: name the place by an object, "
          "`soft=[(dot, .3), ...]`")


def _box(shapes: list) -> tuple:
    """The box in the scene of what these draw, as half its width and height and its middle."""
    ends = [(x - w, y - v, x + w, y + v) for w, _, _, v, x, y in (_paint._outline_box(n, _paint._inverse(p), what=_FIXED) for n, p in shapes)]
    x0, y0 = (min(e[k] for e in ends) for k in (0, 1))
    x1, y1 = (max(e[k] for e in ends) for k in (2, 3))
    return (x1 - x0) / 2, (y1 - y0) / 2, (x0 + x1) / 2, (y0 + y1) / 2


def _place(given) -> tuple:
    if not isinstance(given, (list, tuple)) or len(given) != 2:
        raise TypeError(f"a place of an edge is a pair, a direction or an object and how soft it is there, `(P.LEFT, .3)`, not {given!r}")
    at, soft = given
    if not isinstance(at, Mobject):
        at = tuple(float(_number("a direction", v, None)) for v in tuple(at)[:2])
    return at, _number("how soft an edge is", soft)


def _colors(given) -> tuple | None:
    """The colours across the edge as (place, colour, opacity)."""
    if given is None:
        return None
    if not isinstance(given, dict) or not given:
        raise TypeError('an edge\'s colors= is a dict from places across it, 0 where it begins inside, .5 the outline and 1 its end, '
                        f'`{{0: P.WHITE, .4: "#d9b48f"}}`, not {given!r}')
    out, says = [], any(isinstance(c, (tuple, list)) and len(c) == 2 for c in given.values())
    for at, c in sorted(given.items()):
        if not 0 <= at <= 1:
            raise ValueError(f"a place across an edge is from 0 to 1, not {at!r}")
        c, opacity = c if isinstance(c, (tuple, list)) and len(c) == 2 else (c, 1.0)
        out.append((float(at), tuple(_one_color("an edge", c))[:3], _number("a colour's opacity", opacity)))
    return tuple(out) if says else _faded(out)


def _share(t: float) -> float:
    """How much of a fill is there across a straight edge, from 0 to 1 (the kernel (1 - r^2)^2, cpp/render/coverage2d)."""
    x = 2 * t - 1  # the distance from the outline, in halves of the edge
    a = np.linspace(x, 1, 65)
    f = np.maximum(1 - a * a, 0) ** 2.5  # the kernel's sum along the outline
    return float(np.sum((f[1:] + f[:-1]) / 2) * (1 - x) / 64 / (5 * np.pi / 16))


def _faded(stops: list) -> tuple:
    """Those colours, going out across the edge as a colour alone does."""
    places = sorted({at for at, _, _ in stops} | {k / 10 for k in range(11)})
    out = []
    for at in places:
        after = next((k for k, s in enumerate(stops) if s[0] >= at), len(stops))
        a, b = stops[max(after - 1, 0)], stops[min(after, len(stops) - 1)]
        k = 0.0 if a[0] == b[0] else (at - a[0]) / (b[0] - a[0])
        out.append((at, tuple(p if p is q else p + k * (q - p) for p, q in zip(a[1], b[1])), _share(at)))
    return tuple(out)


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


# -- as the package is written ----------------------------------------------------------------------------------------------
def _made(node) -> None:
    edge: Edged = node.edged
    said, place = edge.said, edge.now(node)
    inner = _paint._inverse(place)
    size = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5  # what a length of the scene is in the node's own
    out = Edge()
    out.soft = said.soft.value * size
    for at, soft in edge.places or ():
        out.add(p := EdgePlace())
        p.soft = soft
        if isinstance(at, Mobject):
            p.translation = (*_paint._seen(node, at), 0.0)
        else:
            w, h, x, y = edge.box
            x, y = x + at[0] * w, y + at[1] * h
            p.translation = (inner[0] * x + inner[2] * y + inner[4], inner[1] * x + inner[3] * y + inner[5], 0.0)
    if said.said["colors"] is not None:
        out.add(stops := StopList())
        for at, color, opacity in said.said["colors"]:
            stops.add(s := GradientStop())
            s.offset, s.fill_color, s.opacity = at, color, opacity
    out.strength = said.grain.value
    node.add(out)
    node.edge = out


def _grained(node) -> None:
    """Gives the edge its grain's picture, if it ever has a grain."""
    grain, edge = node.edged.said.grain.node, node.edge
    v = grain.base("value")
    if not grain.clips("value") and not isinstance(v[0], Expr) and v[0] == 0:
        edge.strength = 0.0
        return
    side, inner = _SIDE * _PIXEL, _paint._inverse(node.edged.now(node))
    node.add(picture := ImagePaint(grains(), wrap=("repeat", "repeat"), type_name="EdgeGrain"))
    edge.grain = PaintUse(picture, _paint._through(inner, (side, 0.0, 0.0, side, 0.0, 0.0)), "user")


def _nodes(*roots) -> list:
    out, stack = [], list(roots)
    while stack:
        out.append(n := stack.pop())
        stack.extend(n.children)
    return out


def place(core, compiler) -> None:
    """Makes the edges of what a compile begins with."""
    if not _ANY:
        return
    some = [n for n in _nodes(core.root, *compiler.outside()) if n.__dict__.get("edged") is not None]
    for node in some:
        _made(node)
    if some:
        core.enroll(*compiler.outside())  # what their places follow


def settle(core) -> None:
    """Makes the edges of what came with the compile, and the grain of all."""
    if not _ANY:
        return
    nodes = _nodes(core.root)
    some = {id(n) for n in nodes if n.__dict__.get("edged") is not None}
    for node in nodes if some else ():
        if isinstance(node, Morph) and any(id(n) in some for n in (node.source, node.target)):
            raise SceneInvalid("a shape with a soft edge does not turn into another yet: fade from one to the other, `P.FadeOut(a)` and "
                               "`P.FadeIn(b)`, or take the edge off, `a.set_edge(None)`", node.site)
        if id(node) in some:
            if node.edge is None:
                _made(node)
            _grained(node)
