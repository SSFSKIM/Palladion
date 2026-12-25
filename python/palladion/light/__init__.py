"""Light on a drawing (C2, docs/doperpowers/specs/2026-12-24-c2-light-authoring.md): `P.Lamp`, `set_light`, and the forms and
colours an author may say by hand.

`set_light` writes down on the node of each filled shape of an object how it is lit (`Lit`). As the package is written, the
nodes are made of that, for the shape as the script left it (`place`): a form, which nothing says otherwise is the outline
swelled, and over it a paint with its lights (package.fbs Form, FormPaint). Last (`settle`) the paint takes the place of the
shape's colour, its colours worked out from the shape's and the lamps'. So what edits, copies, animates or reads a shape needs
to know nothing of light."""

from __future__ import annotations

import functools
import math
import warnings
from dataclasses import dataclass, field, replace
from operator import sub
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Form as FormNode
from palladion.core import FormCaster
from palladion.core import Group as _Group
from palladion.core import FormLamp, FormLight, FormPaint, FormPiece, GradientStop, ImagePaint, PaintUse, Path, StopList
from palladion.core.nodes import Morph
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr, call_site
from palladion.geometry.arc import Dot
from palladion.mobject.effects import _number, _one_color
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint
from palladion.rig.sheet import Lying, at_rest, lying

from . import form as F

__all__ = ["Lamp", "Palette", "Form", "Ball", "Capsule", "Dent"]

# The key lamp's borders: where each lies in how far a place is turned to the lamp, how wide it is, how strong the lamp must
# be for it (LightGain, cut), and how much it covers.
_BORDERS = {"seam": (-.02, .30, 2.0, 0.0, 1.0), "light": (.20, .24, 2.0, .5, 1.0), "hot": (.80, .20, 1.0, .3, .9)}
_OTHER = (.42, .30, 1.0, 0.0, .6)
# The thin edge of a far lamp where a form turns away from who looks, between these two of 1 less how far it is turned to him.
_RIM, _TURNED = (.62, .22, 1.0, 0.0, .62), (.36, .72)
_PROFILE = ((0.0, 1.0), (.3, .784), (.7, .216), (1.0, 0.0))  # a smooth step, over _ENDS
_ENDS = (-.3125, .3125)
_GRAIN, _MARKS, _SHARE = 1.1, .8, .62
# Of an image of marks: as many pixels as the brush's size is long, but no more than a frame of 4K shows of it, and some even so.
_PIXELS, _HAIRS, _LINES, _LEAST = 640, 1024, 2160, 16


class Lamp(Dot):
    """Where light on drawings comes from: `P.Lamp(candle, front=1.5)` follows the candle, `front` before the picture, towards
    the viewer, and `P.Lamp(direction=(-.8, .5, .3))` is far away on that side. It is seen by what it lights alone
    (`fox.set_light(lamp)`); draw the flame yourself.

    It is moved, coloured and faded as a dot is. `front`, `strength` and `reach` are trackers:
    `lamp.front.animate.set_value(.5)`. At `reach` from it its light is half as strong; None: as strong everywhere."""

    def __init__(self, at=None, *, direction=None, front=1.5, color=F.LAMP, strength=1.0, reach=None, key: str | None = None):
        if (at is None) == (direction is None):
            raise ValueError("a lamp is at a place, `P.Lamp(candle, front=1.5)`, or shines from a direction, "
                             "`P.Lamp(direction=(-.8, .5, .3))`: say one of the two")
        follows = isinstance(at, Mobject)
        # A dot nobody sees, whose stroke of no width has an opacity all the same: `set_opacity` and `fade` say it.
        super().__init__(at.get_center() if follows else (0, 0, 0) if at is None else (*tuple(at)[:2], 0), radius=1e-4, fill_opacity=0,
                         stroke_opacity=1, stroke_width=0, color=color, key=key)
        if follows:
            self.always.move_to(at)
        self.far = at is None
        self.strength = ValueTracker(_number("a lamp's strength", strength))
        lamp = self._lamp = FormLamp(far=self.far)
        if self.far:
            x, y, z = (fold(v) for v in direction)
            if not any(map(is_expr, (x, y, z))) and x == y == z == 0:
                raise ValueError("a lamp's direction is where its light comes from, not (0, 0, 0)")
            far = X.sqrt(x * x + y * y + z * z)
            lamp.translation = (x / far, y / far, z / far)
        else:
            self.front = ValueTracker(_number("how far a lamp is before the picture", front, None))
            self.reach = ValueTracker(0.0 if reach is None else _number("a lamp's reach", reach))
            lamp.translation, lamp.reach = (0.0, 0.0, self.front.value), self.reach.value
        lamp.gain = self.strength.value * self.node.read("opacity") * self.node.read("visible") * self.node.read("stroke_opacity")
        self.node.add(lamp, self.strength.node, *(() if self.far else (self.front.node, self.reach.node)))


@dataclass(frozen=True)
class Palette:
    """The colours a painter lays on a shape: in the shade, where light turns, in the light, in hot light. `other` is a second
    lamp's light on it."""

    shade: object
    seam: object
    light: object
    hot: object
    other: object = None


class Stuff(NamedTuple):
    """How light lies on something: how wide its borders are, how rough, and how much they go along brush marks. `hairs`: they break
    up in fine hairs, and not in the marks of a brush."""

    edge: float = 1.0
    grain: float = .8
    brush: float = .7
    hairs: bool = False


#: What a painter does on each, for `set_light(stuff=)`: calm wide borders on skin, and on cloth narrow ones, all in marks.
STUFFS = {"skin": Stuff(1.25, .5, .25), "hair": Stuff(1.0, 1.0, .9), "cloth": Stuff(.85, 1.0, 1.0), "fur": Stuff(1.0, 1.0, .9, True)}


# -- forms said by hand ----------------------------------------------------------------------------------------------------
@dataclass(frozen=True)
class Ball:
    """A ball of a form: `at` a point or an object, `radius`, and how high its middle lies over the picture."""

    at: object
    radius: object
    height: object = 0.0
    flat: float = 1.0


@dataclass(frozen=True)
class Capsule:
    """A limb of a form from one place to another; `radius` and `height` one number, or one for each end."""

    start: object
    end: object
    radius: object
    height: object = 0.0
    flat: float = .9


@dataclass(frozen=True)
class Dent:
    """A hollow in a form, `depth` deep, or a cheek where that is below 0."""

    at: object
    radius: object
    depth: object


class Form:
    """A form of balls, capsules and dents, in that order, `melt` how softly they run into each other."""

    def __init__(self, *pieces, melt=.1):
        if not pieces or not all(isinstance(p, (Ball, Capsule, Dent)) for p in pieces):
            raise TypeError("a form is made of `P.Ball`, `P.Capsule` and `P.Dent`, one at least")
        self.pieces, self.melt = pieces, _number("a form's melt", melt)

    def _under(self, memo: dict) -> Form:
        """It on a copy that `memo` made, whose own parts it names."""
        def new(v):
            return memo.get(id(v), v) if isinstance(v, Mobject) else v

        out = Form.__new__(Form)
        out.melt, out.pieces = self.melt, tuple(replace(p, **{k: new(v) for k, v in vars(p).items()}) for p in self.pieces)
        return out

    def _on(self, node, place) -> FormNode:
        """It on a shape, whose own coordinates `place` takes to the scene's."""
        inner = _paint._inverse(place)
        size = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
        marks, of, pieces = [], {}, []

        def mark(at, radius, height) -> int:
            key = (id(at) if isinstance(at, Mobject) else tuple(map(fold, tuple(at)[:2])), radius, height)
            if key not in of:
                of[key] = len(marks)
                if isinstance(at, Mobject):
                    marks.append((*_paint._seen(node, at), height * size, radius * size))
                else:
                    x, y = key[0]
                    marks.append((inner[0] * x + inner[2] * y + inner[4], inner[1] * x + inner[3] * y + inner[5], height * size, radius * size))
            return of[key]

        for p in self.pieces:
            if isinstance(p, Dent):
                k = mark(p.at, _number("a dent's radius", p.radius), -_number("a dent's depth", p.depth, None))
                pieces.append(FormPiece("swell", (k, k)))
                continue
            if isinstance(p, Ball):
                k = mark(p.at, _number("a ball's radius", p.radius), _number("a ball's height", p.height, None))
                pieces.append(FormPiece("capsule", (k, k), flat=p.flat))
                continue
            (r0, r1), (z0, z1) = (v if isinstance(v, (tuple, list)) else (v, v) for v in (p.radius, p.height))
            r, z = lambda v: _number("a capsule's radius", v), lambda v: _number("a capsule's height", v, None)
            pieces.append(FormPiece("capsule", (mark(p.start, r(r0), z(z0)), mark(p.end, r(r1), z(z1))), flat=p.flat))
        out = FormNode(pieces, marks)
        out.melt = self.melt * size
        return out


# -- light on an object ----------------------------------------------------------------------------------------------------
@dataclass
class Light:
    """What `set_light` gave an object. `more` and `edge` are trackers: `fox.light.more.animate.set_value(.3)` brings the light
    further round it, by that much of the way from -1, turned from the lamp, to 1, turned to it. A copy of the object shares it."""

    lamps: tuple
    more: ValueTracker
    edge: ValueTracker
    shade: tuple = field(repr=False)

    def __deepcopy__(self, memo) -> Light:  # a copy of a shape stands under the same lamps
        return self


def _empty(node) -> bool:
    """Whether it has no fill: at the end of a compile, whether it never has one."""
    v = node.base("fill_opacity")
    return not isinstance(v, Expr) and float(v) == 0 and not node.clips("fill_opacity")


def _colour_of(v) -> tuple | None:
    """A colour in numbers, one that follows a value as the film begins; None for one that isn't known then."""
    from palladion.rig.reads import as_it_begins

    try:
        return tuple(as_it_begins(c) if isinstance(c, Expr) else float(c) for c in tuple(v)[:3])
    except (NotImplementedError, ValueError):
        return None


def _each(given, what: str, made: Callable, shapes: list) -> list:
    """What `given`, one for all or one for each colour, says of each of the shapes: by the colour it has, or one that looks the same."""
    if not isinstance(given, dict):
        return [made(given)] * len(shapes)
    named = [(_colour_of(_one_color(what, c)), made(v)) for c, v in given.items()]
    out, left = [], dict(enumerate(given))
    for m in shapes:
        now = _colour_of(m.node.base("fill_color"))
        far = [max(map(abs, map(sub, now, c))) if now and c else 1.0 for c, _ in named]
        k = far.index(min(far)) if min(far, default=1.0) < .03 else None
        out.append(made(None) if k is None else named[k][1])
        left.pop(k, None)
    if left:
        have = sorted({_hex(c) for m in shapes if (c := _colour_of(m.node.base("fill_color")))})
        odd = ", ".join(_hex(named[k][0]) if named[k][0] else repr(c) for k, c in left.items())
        text = f"{what}= is said of {odd}, and nothing here has such a colour: there is {', '.join(have[:12])}"
        if len(left) == len(named):
            raise ValueError(text)
        warnings.warn_explicit(text, UserWarning, *call_site())  # one table may serve several drawings
    return out


def _hex(c: tuple) -> str:
    return "#" + "".join(f"{round(255 * min(max(v, 0), 1)):02x}" for v in c)


def _form(v) -> Form | None:
    if v is not None and not isinstance(v, Form):
        raise TypeError(f"form= is a `P.Form(...)`, or one for each colour, `{{\"#c98a5a\": P.Form(...)}}`, not {v!r}")
    return v


def _palette(v) -> Palette | None:
    if v is not None and not isinstance(v, Palette):
        raise TypeError(f"palette= is a `P.Palette(shade, seam, light, hot)`, or one for each colour, `{{\"#c98a5a\": P.Palette(...)}}`, not {v!r}")
    return v and Palette(*(None if c is None else tuple(_one_color("a palette", c)) for c in vars(v).values()))


def _stuff(v) -> Stuff:
    if v is not None and (not isinstance(v, str) or v not in STUFFS):
        raise ValueError(f"stuff= is one of {', '.join(map(repr, STUFFS))}, or one for each colour, `{{\"#c98a5a\": \"skin\"}}`, not {v!r}")
    return Stuff() if v is None else STUFFS[v]


def lit(h, lamps: tuple, form, palette, shade, more, edge, grain, brush, stuff) -> Light | None:
    from palladion.mobject.effects import _refuse

    shapes = [m for m in h.get_family() if m.node is not None and _paint.takes_gradients(m.node) and not isinstance(m, Lamp)]
    for m in shapes:
        m.node.__dict__.pop("lit", None)
    if not lamps:
        return None
    if not all(isinstance(lamp, Lamp) for lamp in lamps):
        raise TypeError(f"light comes from lamps, `P.Lamp(candle)`, not from {next(v for v in lamps if not isinstance(v, Lamp))!r}")
    if not shapes:
        if h.node is not None:
            _refuse(h, "light")
        raise NotImplementedError(f"{h!r} has no shapes, and light is on shapes: a text or an image has none yet")
    said = [_each(v, what, made, shapes) for what, v, made in (("form", form, _form), ("palette", palette, _palette), ("stuff", stuff, _stuff))]
    said = {id(m.node): each for m, *each in zip(shapes, *said)}
    out = Light(lamps, ValueTracker(_number("more light", more, None)), ValueTracker(_number("a light's edge", edge)), tuple(_one_color("the shade", shade)))
    grain, brush = (float(_number(what, v)) for what, v in (("a light's grain", grain), ("its brush", brush)))
    number = _begins([m.node for m in shapes])
    lies = [lying(m, number) for m in shapes]
    alone, figures = [], [on for on in lies if on is not None]
    for node in (m.node for m, on in zip(shapes, lies) if on is None):
        a, b, c, d, e, f = _paint._scene_from_local(node, "light", "light the object before it follows", number=number)
        lines = [] if not isinstance(node, Path) or isinstance(node.points, tuple) else F.flattened(node.verbs, node.points)
        placed = [np.stack([a * p[:, 0] + c * p[:, 1] + e, b * p[:, 0] + d * p[:, 1] + f], 1) for p in lines]
        if lines and not _holds(np.vstack(placed)) and _holds(np.vstack(lines)):  # of no size yet, by no value that says when it has one
            a, b, c, d, placed = 1.0, 0.0, 0.0, 1.0, [p + (e, f) for p in lines]
        alone.append(Placed(node, (a, b, c, d, e, f), placed))
    bodies = ([Body(alone)] if alone else []) + _bodies(figures, number)
    if odd := next((p for body in bodies for p in body.placed if not p.lines and said[id(p.node)][0] is None), None):
        raise NotImplementedError(f"{_paint._named(odd.node)} has no fixed outline to swell into a form: say its form, `set_light(lamp, form=P.Form(...))`")
    for body in bodies:
        light_body(body, said, out, grain, brush)
    return out


def _begins(nodes: list) -> Callable:
    """How what follows a value is read for light: as the film begins, but where a size is less than the shape's own then, with the
    value that makes it that. So what grows out of nothing is lit as what it grows to, each part in its place."""
    from palladion.rig.reads import as_it_begins

    sizes, instead = {}, {}
    for node in nodes:
        while node is not None:
            sizes |= {id(v): v for v in node.base("scale")[:2] if isinstance(v, Expr)}
            node = node.parent
    for size in sizes.values():
        try:
            if abs(as_it_begins(size, instead)) >= 1:
                continue
            graph = X.Graph()
            graph.index(size)
            for read in (*graph.reads, "time"):
                if read in instead:
                    continue
                low, high = (as_it_begins(size, instead | {read: v}) for v in (0.0, 1.0))
                if abs(high - low) < 1e-6:
                    continue
                got = instead | {read: (math.copysign(1, high or low) - low) / (high - low)}  # as if it grew evenly with it
                if .5 < abs(as_it_begins(size, got)) < 2:
                    instead = got
                    break
        except (NotImplementedError, ValueError):  # refused where its place is asked for
            continue
    return lambda v: as_it_begins(v, instead)


class Placed(NamedTuple):
    """A shape of a body: its `node`, its `place` as drawn when it was lit, which takes its own coordinates to the drawing's, its
    outline's `lines` there, and whether it swells besides the whole, which what is painted on it doesn't."""

    node: object
    place: tuple
    lines: list
    swells: bool = True


class Body:
    """Shapes lit as one. What is worked out of them serves every copy. `beside`: the lines of more that belong to it and aren't lit
    with it, each with whether it fills by even and odd. `relief`: how much higher it is at places of the drawing than its outline
    swelled. `across`: how large the whole is of which it is a part, in its own lengths: a painter takes a smaller brush for a hand
    than for the coat, but not one as much smaller as the hand is. `scale`: how large such a length is in the scene. `fine`: how many
    pixels a frame of 4K has to it where it is seen the largest (`_look`).

    A shape without a fill as the script left it is no part of the body: it is one of its own, if something fills it later."""

    def __init__(self, placed: Sequence[Placed], beside: Sequence = (), relief: Callable | None = None, across: float | None = None, scale: float = 1.0, alone: bool = False):
        self.placed = [p for p in placed if not p.lines or _holds(np.vstack(p.lines))]
        self.nodes, self.lines = [p.node for p in self.placed], [p.lines for p in self.placed]
        self.evenodd = [_evenodd(n) for n in self.nodes]
        self.beside, self.relief, self.across, self.scale = beside, relief, across, scale
        self.fine = scale * _LINES / 8
        self.alone, self.apart = alone, {}
        self.owns: dict = {}
        self.images: dict = {}
        self.turned: dict = {}

    @functools.cached_property
    def filled(self) -> list[bool]:
        return [self.alone or not _empty(n) for n in self.nodes]

    def part(self, k: int) -> tuple:
        """The body that the k-th shape is a part of, and which."""
        if self.filled[k]:
            return self, k
        if k not in self.apart:
            self.apart[k] = Body([self.placed[k]], across=self.across, scale=self.scale, alone=True)
        return self.apart[k], 0

    @functools.cached_property
    def drawn(self) -> bool:
        """Whether an outline is known to swell and to lay brush marks round."""
        return any(lines for lines, filled in zip(self.lines, self.filled) if filled) or any(lines for lines, _ in self.beside)

    @functools.cached_property
    def grid(self) -> F.Grid:
        every = [*(lines for lines, filled in zip(self.lines, self.filled) if filled), *(lines for lines, _ in self.beside)]
        every = np.vstack([p for lines in every for p in lines])
        return F.Grid((*every.min(0), *every.max(0)), 128, 4)

    @functools.cached_property
    def inside(self) -> np.ndarray:
        """Which cells it holds."""
        out = np.zeros((self.grid.rows, self.grid.cols), bool)
        for lines, evenodd, filled in (*zip(self.lines, self.evenodd, self.filled), *((*b, True) for b in self.beside)):
            if filled:
                out |= self.grid.inside(lines, evenodd)
        return out

    @functools.cached_property
    def whole(self) -> np.ndarray:
        z = F.swelled(self.grid, self.inside)
        if self.relief is not None:
            x, y = np.meshgrid(*self.grid.middles())
            z = z + self.relief(np.stack([x.ravel(), y.ravel()], 1)).reshape(z.shape)
        return z

    def own(self, k: int) -> tuple:
        """The whole's swell and some of the k-th shape's own on it, over that shape alone."""
        if k not in self.owns:
            p = np.vstack(self.lines[k])
            own = F.Grid((*p.min(0), *p.max(0)), 64, 3)
            x, y = own.middles()
            z = self.grid.seen(self.whole, x[None, :], y[:, None])
            if self.placed[k].swells:
                up = F.swelled(own, own.inside(self.lines[k], self.evenodd[k]))
                z = z + F.share(up.max(), self.whole.max()) * np.maximum(up, -3 * own.cell)
            low, high = float(z.min()), float(max(z.max(), z.min() + 1e-6))
            self.owns[k] = own, np.rint((z - low) / (high - low) * 65535).astype(np.uint16), low, high
        return self.owns[k]

    def image(self, hairs: bool = False) -> tuple:
        """The brush marks on it, or `hairs`, as an image, and how far its numbers lead."""
        size = max(self.grid.size)
        brush = size if self.across is None else (size * max(self.across, size)) ** .5
        key = hairs, max(min(_HAIRS if hairs else _PIXELS, self.fine * brush), _LEAST)
        if key not in self.images:
            outlines = [*(lines for lines, filled in zip(self.lines, self.filled) if filled), *(lines for lines, _ in self.beside)]
            self.images[key] = F.strokes(self.grid, outlines, self.inside, brush, key[1], hairs=hairs)
        return self.images[key]

    def strokes(self, inner: tuple, hairs: bool = False) -> tuple:
        """The brush marks for a shape whose own coordinates `inner` takes the drawing's to, and how far they lead there: the way
        to a mark's middle is along the shape's own axes."""
        (pixels, reach), (a, b, c, d) = self.image(hairs), inner[:4]
        far = max(abs(a) + abs(c), abs(b) + abs(d))
        if a > 0 and max(abs(b), abs(c), abs(a - d)) < 1e-3 * far:
            return pixels, reach * a
        turn = tuple(round(v / far, 3) for v in (a, b, c, d))
        if (key := (id(pixels), *turn)) not in self.turned:
            x, y = (pixels[..., k].astype(np.float32) - 128 for k in (0, 1))
            way = [np.clip(np.rint(128 + u * x + v * y), 0, 255) for u, v in (turn[::2], turn[1::2])]
            self.turned[key] = np.dstack([*way, pixels[..., 2:]]).astype(np.uint8)
            self.turned[key].setflags(write=False)
        return self.turned[key], reach * far


def _holds(points: np.ndarray) -> bool:
    """Whether an outline holds anything: a level line doesn't, nor does a point."""
    return bool(np.ptp(points, 0).min() > 1e-9 * (1 + np.abs(points).max()))


def _evenodd(node) -> bool:
    return bool(getattr(node, "fill_rule", 0))


def _bodies(figures: list[Lying], number: Callable) -> list[Body]:
    """Shapes on figures, as the bodies they are (`rig.sheet`)."""
    out, by_body = [], {}
    sizes = {id(by): _size(by, number) for by in {id(on.by): on.by for on in figures}.values()}
    across = max((size * long for size, long in sizes.values()), default=1.0)
    for on in figures:
        place = (float(on.M[0, 0]), float(on.M[1, 0]), float(on.M[0, 1]), float(on.M[1, 1]), float(on.t[0]), float(on.t[1]))
        lines = [] if on.points is None else F.flattened(on.verbs, on.points)
        placed = Placed(on.path.node, place, lines, on.by._swells(on.path))
        by_body.setdefault(on.body, {}).setdefault(on.one, (on.by, []))[1].append(placed)
    for ones in by_body.values():
        for one, (by, placed) in ones.items():  # a lid lies on the head that it is drawn for, and what is on no other drawing with each
            beside = [(p.lines, _evenodd(p.node)) for p in ones.get((), (by, []))[1] if not _empty(p.node)] if one else []
            scale = sizes[id(by)][0]
            out.append(Body(placed, beside, by._relief, across / scale or None, scale))
    return out


def _size(by, number: Callable) -> tuple[float, float]:
    """How large a length of a figure is in the scene, and how large the figure is as it was drawn, all of it."""
    a, b, c, d, _, _ = _paint._scene_from_local(by.node, placed=False)
    ends = [end for m in by.get_family() if m.node is not None and _paint.takes_gradients(m.node) and (on := lying(m, number)) is not None
            and on.by is by and on.points is not None and len(on.points) for end in (on.points.min(0), on.points.max(0))]
    return max(abs(a * d - b * c) ** .5, 1e-9), float(np.ptp(ends, 0).max()) if ends else 0.0


@dataclass(eq=False)
class Lit:
    """How a node is lit, written on it as `lit`: as part `k` of `body`, its form the swell of that or `form`, its colours those that
    follow from its own or `palette`'s, `grain` and `brush` those of its `stuff` with what was said of them. `place` took its
    own coordinates to the drawing's when it was lit, and `verbs` and `points` were its outline then, None for one that a figure
    bent, which nothing edits."""

    body: Body
    k: int
    place: tuple
    verbs: object
    points: object
    form: Form | None
    palette: Palette | None
    stuff: Stuff
    lamps: tuple
    said: Light
    grain: float
    brush: float

    def under(self, memo: dict) -> Lit:
        """It on a copy that `memo` made: lit by the lamps copied with it, and by the same ones where they weren't."""
        lamps = tuple(memo.get(id(lamp), lamp) for lamp in self.lamps)
        return replace(self, lamps=lamps, form=self.form and self.form._under(memo))

    def now(self, node) -> tuple:
        """The map from the node's own coordinates to the drawing's as it was lit. An edit since, or a copy placed elsewhere,
        has moved its points."""
        if self.points is None or (points := getattr(node, "points", None)) is self.points:
            return self.place
        moved = None
        if isinstance(points, tuple) and isinstance(self.points, tuple) and len(points) == len(self.points):
            if all(a is b or not (is_expr(a) or is_expr(b)) and a == b for a, b in zip(points, self.points)):
                return self.place
        if isinstance(points, np.ndarray) and isinstance(self.points, np.ndarray):
            old, new = self.points.reshape(-1, 2), points.reshape(-1, 2)
            if not np.array_equal(self.verbs, node.verbs):  # the same curves said otherwise
                old, new = F.corners(self.verbs, old), F.corners(node.verbs, new)
            if len(old) == len(new):
                if np.array_equal(old, new):
                    return self.place
                m = _paint.affine(old, new)
                if np.abs(old @ np.reshape(m[:4], (2, 2)) + m[4:] - new).max() <= 1e-4 * np.ptp(new, 0).max():
                    moved = m
        if moved is None or abs(moved[0] * moved[3] - moved[1] * moved[2]) < 1e-12:
            raise SceneInvalid(f"{_paint._named(node)} has another outline than when it was lit: say `set_light` after the edit", node.site)
        return _paint._through(self.place, _paint._inverse(moved))

    def kept(self, node) -> Lit:
        """It on a node that is about to bend, by the outline it has now."""
        try:
            return replace(self, place=self.now(node), verbs=None, points=None)
        except SceneInvalid:  # it may be lit again yet, and is refused where it isn't
            return self


TRIAL: list = []
_ANY = False  # whether anything was ever lit here


def light_body(body: Body, said: dict, light: Light, grain: float, brush: float) -> None:
    """Lights the shapes of one body, by what is `said` of each node, its form, palette and stuff. Without a form said by hand they
    are one swelled from all their outlines. It is only written down: a shape may be moved, scaled, turned or copied after."""
    global _ANY
    _ANY = True
    for k, (node, place, *_) in enumerate(body.placed):
        verbs, points = (None, None) if node.__dict__.get("bent") else (getattr(node, "verbs", None), getattr(node, "points", None))
        form, palette, stuff = said[id(node)]
        node.lit = Lit(body, k, place, verbs, points, form, palette, stuff, light.lamps, light, stuff.grain * grain, stuff.brush * brush)


def _swelled(body: Body, k: int, inner: tuple) -> FormNode:
    """The swell of the k-th shape, as one picture of heights."""
    grid, heights, low, high = body.own(k)
    size = F.DEPTH * abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
    piece = FormPiece("picture", (0, 0), heights=heights, size=grid.size, low=low * size, high=high * size,
                      place=_paint._through(inner, (1.0, 0.0, 0.0, 1.0, grid.x0, grid.y0)))
    return FormNode([piece], [(0.0, 0.0, 0.0, 0.0)])


def _light(lamp, name: str, border: tuple, lit: Lit, grain: float, turned: tuple = (0.0, 0.0)) -> FormLight:
    at, soft, gain, cut, cover = border
    stops = []
    for offset, alpha in _PROFILE:
        s = GradientStop()
        s.offset, s.opacity = offset, alpha * cover
        stops.append(s)
    out = FormLight(lamp._lamp, StopList(*stops), ends=_ENDS, cut=cut, grain=grain, rim=turned)
    out.at, out.softness, out.gain = at - lit.said.more.value, soft * lit.stuff.edge * lit.said.edge.value, gain
    out.part, out.of = name, lamp
    return out


def _made(node) -> None:
    """Gives a node the nodes of its light."""
    lit = node.lit
    (body, k), place = lit.body.part(lit.k), lit.now(node)
    inner = _paint._inverse(place)
    form = lit.form._on(node, place) if lit.form is not None else _swelled(body, k, inner)
    strokes, reach = None, 0.0
    node.add(form)
    if (lit.brush > 0 or lit.grain > 0) and body.drawn:
        pixels, reach = body.strokes(inner, lit.stuff.hairs)
        node.add(drawn := ImagePaint(pixels))
        grid = body.grid
        strokes = PaintUse(drawn, _paint._through(inner, (grid.size[0], 0.0, 0.0, grid.size[1], grid.x0, grid.y0)), "user")
    key, *others = lit.lamps
    grain = _GRAIN * lit.grain if strokes is not None else 0.0
    node.add(paint := FormPaint(form, *(_light(lamp, "other", _OTHER, lit, grain) for lamp in others),
                                *(_light(key, name, border, lit, grain) for name, border in _BORDERS.items()),
                                *(_light(lamp, "rim", _RIM, lit, grain, _TURNED) for lamp in others if lamp.far),
                                strokes=strokes, reach=_MARKS * max(lit.brush, 1e-4) * reach, share=_SHARE))
    paint.by = lit


def _unmade(node) -> None:
    paints = [c for c in node.children if isinstance(c, FormPaint)]
    gone = {id(n) for p in paints for n in (p, p.form, p.strokes and p.strokes.node)}
    for c in [c for c in node.children if id(c) in gone]:
        node.children.remove(c)
        c.parent = None


# -- as the package is written ----------------------------------------------------------------------------------------------
def _under(*roots) -> list:
    nodes, stack = [], list(roots)
    while stack:
        nodes.append(n := stack.pop())
        stack.extend(n.children)
    return nodes


def _top(node):
    while node.parent is not None:
        node = node.parent
    return node


def _look(nodes: list, scene) -> None:
    """Tells each body of what is lit how fine a frame shows it where it is seen the largest: as the film begins or as its plays leave
    it, from the nearest that the camera was at the end of one."""
    from palladion.rig.reads import as_it_begins, as_left
    from palladion.timeline.script_state import _ValueUnknown
    from palladion.timeline.view import frame_height, frame_of

    state, high = scene._script, frame_height(scene)
    near = min(v for v in (frame_of(scene)[1], state and state.nearest) if v)
    fine, size = _LINES / min(map(float, scene.core.frame_size)) * high / near, {}
    for node in nodes:
        body = node.lit.body.part(node.lit.k)[0]
        seen = [(node, as_it_begins)]
        if state is not None:
            seen.append((state.memo.get(id(node), node), lambda v: as_left(v, state)))
        for one, number in seen:
            try:
                size[body] = max(size.get(body, body.scale), _length(one, node.lit, number))
            except (NotImplementedError, ValueError, SceneInvalid, _ValueUnknown):  # not known, or another drawing by then
                size.setdefault(body, body.scale)
    for body, long in size.items():
        body.fine = fine * long


def _length(node, lit: Lit, number: Callable) -> float:
    """How large in the scene a length is of the drawing that a node was lit in, where the node now is."""
    from palladion.mobject.frame import linear_of
    from palladion.rig.reads import is_scene

    a, b, c, d = lit.now(node)[:4]
    area = 1 / abs(a * d - b * c)
    while node is not None and not is_scene(node):
        a, b, c, d = (number(v) if isinstance(v, Expr) else float(v) for v in linear_of(node)[:2, :2].flat)
        area, node = area * abs(a * d - b * c), node.parent
    return area ** .5


def place(core, compiler) -> None:
    """Makes the light of what a compile begins with, and puts the lamps on the scene that nothing else does."""
    if not _ANY:
        return
    from palladion.mobject.membership import reachable

    lit = [n for n in _under(core.root, *compiler.outside()) if n.__dict__.get("lit") is not None]
    if not lit:
        return
    _look(lit, compiler.s)
    for node in lit:
        _made(node)
    comes = {id(h.node) for h in reachable([h for item in compiler.items for h in _brought(item) if h is not None]) if h.node is not None}
    for lamp in {id(lamp): lamp for n in lit for lamp in n.lit.lamps}.values():
        if lamp.node.parent is None and id(lamp.node) not in comes:  # what holds one is not shown for it (`settle`)
            core.root.add(lamp.node)
    core.enroll(*compiler.outside())  # what the lamps follow


def _brought(item) -> list:
    """What a timeline's item brings on the scene. One that is prepared only as the compile comes to it is not asked."""
    from palladion.timeline.animation import manim_flags
    from palladion.timeline.composition import AnimationGroup

    if item.__dict__.get("_deferred") or not hasattr(item, "introduces"):
        return []
    if isinstance(item, AnimationGroup):  # its members are asked by themselves
        return item._handles() if manim_flags(item)[0] else []
    return [*(item._handles() if manim_flags(item)[0] else item.introduces()), *(h for h, _ in item.introduces_at_end()),
            *(h for h, _ in item.replaces())]


def settle(core, nets: dict) -> None:
    """Has the light on each shape take the place of the shape's colour. `nets` keeps those that it lies on (`rig.sheet.at_rest`)."""
    if not _ANY:
        return
    nodes, kept, bare, shone = _under(core.root), [], {}, set()
    lit = {id(n) for n in nodes if n.__dict__.get("lit") is not None}
    for node in nodes if lit else ():
        if isinstance(node, Morph) and any(id(n) in lit for n in (node.source, node.target)):
            raise SceneInvalid("a shape with light on it does not turn into another yet, for its form would have to: fade from one to "
                               "the other, `P.FadeOut(a)` and `P.FadeIn(b)`, or take the light off, `a.set_light(None)`", node.site)
    for node in nodes:
        if id(node) not in lit:
            continue
        if node.fill_paint is not None:
            kept.append(_paint._named(node))
            _unmade(node)
            continue
        if _empty(node):
            bare.setdefault(id(node.lit.said), node)
            _unmade(node)
            continue
        shone.add(id(node.lit.said))
        paint = next((c for c in node.children if isinstance(c, FormPaint)), None)
        if paint is None:  # it came with the compile
            _made(node)
            paint = node.children[-1]
        for lamp in paint.by.lamps:
            top = _top(lamp.node)
            if top is not core.root:
                core.root.add(top)
                if top is not lamp.node:  # what holds it was not put on the scene
                    top.visible = 0.0
            if not lamp.far and isinstance(lamp.node, Path) and not isinstance(lamp.node.points, tuple):
                p = np.asarray(lamp.node.points).reshape(-1, 2)
                x, y = (p.min(0) + p.max(0)) / 2
                lamp._lamp.translation = (float(x), float(y), lamp.front.value)
        _colour(node, paint, paint.by)
        node.rest = at_rest(core, node, nets)
        node.fill_paint = PaintUse(paint, unit="user" if node.rest is None else "rest")
    for casts, users, amount, (reach, soft, lift) in TRIAL:
        ids = {id(m.node) for u in users for m in u.get_family() if m.node is not None}
        made = []
        for of, alpha in casts:
            core.root.add(at := _Group())
            at.opacity = alpha
            at.add(f := of._on(at, (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)))
            made.append(FormCaster(at, f))
        count = 0
        for node in nodes:
            n = node
            while n is not None and id(n) not in ids:
                n = n.parent
            if n is None or id(node) not in lit or node.fill_paint is None or not isinstance(node.fill_paint.node, FormPaint):
                continue
            inner = _paint._inverse(node.lit.now(node))
            k = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
            paint = node.fill_paint.node
            paint.casters, paint.shadow = tuple(made), (reach * k, soft * k, lift * k)
            for light in paint.children:
                if isinstance(light, FormLight) and not light.lamp.far:
                    light.shadowed = amount
            count += 1
        print("TRIAL", len(made), "casters on", count, "shapes")
    if bare := [_paint._named(n) for said, n in bare.items() if said not in shone]:
        warnings.warn(f"set_light: {', '.join(sorted(bare))} never has a fill, and light is on what is filled: give it `fill_opacity=1`",
                      stacklevel=2)
    if kept:
        warnings.warn(f"set_light: {', '.join(sorted(set(kept)))} keep their gradient or picture and are not lit: give a shape one "
                      "colour to light it", stacklevel=2)


def _now(node) -> tuple:
    """A node's colour: numbers where it stays."""
    c = node.base("fill_color")
    still = not node.clips("fill_color") and not any(isinstance(v, Expr) for v in c)
    return tuple(map(float, c)) if still else tuple(node.read("fill_color", k) for k in range(3))


def _colour(node, paint, lit: Lit) -> None:
    made: dict = {}

    def of(name: str, lamp) -> tuple:
        if name == "rim":
            return tuple(X.minimum(1.12 * v + .05, 1.0) if isinstance(v, Expr) else min(1.12 * v + .05, 1.0) for v in of("other", lamp))
        given = getattr(lit.palette, name, None)
        if given is not None:
            return given[:3]
        if id(lamp) not in made:
            made[id(lamp)] = F.colours(_now(node), _now(lamp.node), lit.said.shade)
        return made[id(lamp)][name]

    paint.fill_color = of("shade", lit.lamps[0])
    for light in paint.children:
        if isinstance(light, FormLight):
            for stop in light.children[0].children:
                stop.fill_color = of(light.part, light.of)
