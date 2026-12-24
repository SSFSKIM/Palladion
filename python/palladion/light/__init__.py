"""Light on a drawing (C2, docs/doperpowers/specs/2026-12-24-c2-light-authoring.md): `P.Lamp`, `set_light`, and the forms and
colours an author may say by hand.

`set_light` gives each filled shape of an object the nodes of its light, as children of its own node: a form, which nothing
says otherwise is the outline swelled, and over it a paint with its lights (package.fbs Form, FormPaint). The shape goes on
having the colour it has: only as the package is written (`settle`) does the paint take the colour's place, its colours worked
out from the shape's and the lamps'. So what sets, animates or reads a colour needs to know nothing of light."""

from __future__ import annotations

import warnings
from dataclasses import dataclass, field
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Form as FormNode
from palladion.core import FormLamp, FormLight, FormPaint, FormPiece, GradientStop, ImagePaint, PaintUse, Path, RestMesh, StopList
from palladion.core.nodes import Morph
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr
from palladion.geometry.arc import Dot
from palladion.mobject.effects import _number, _one_color
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint
from palladion.rig.sheet import lying, nets

from . import form as F

__all__ = ["Lamp", "Palette", "Form", "Ball", "Capsule", "Dent"]

# The key lamp's borders: where each lies in how far a place is turned to the lamp, how wide it is, how strong the lamp must
# be for it (LightGain, cut), and how much it covers.
_BORDERS = {"seam": (-.02, .30, 2.0, 0.0, 1.0), "light": (.20, .24, 2.0, .5, 1.0), "hot": (.80, .20, 1.0, .3, .9)}
_OTHER = (.42, .30, 1.0, 0.0, .6)
_PROFILE = ((0.0, 1.0), (.3, .784), (.7, .216), (1.0, 0.0))  # a smooth step, over _ENDS
_ENDS = (-.3125, .3125)
_GRAIN, _MARKS, _SHARE = 1.1, .6, .55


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
        super().__init__(at.get_center() if follows else (0, 0, 0) if at is None else (*tuple(at)[:2], 0), radius=.02, fill_opacity=0,
                         color=color, key=key)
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
        lamp.gain = self.strength.value * self.node.read("opacity") * self.node.read("visible")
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

    def _on(self, node, place) -> FormNode:
        """It on a shape, whose own coordinates `place` takes to the scene's."""
        inner = _paint._inverse(place)
        size = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
        marks, of, pieces = [], {}, []

        def mark(at, radius, height) -> int:
            key = (id(at) if isinstance(at, Mobject) else tuple(map(fold, tuple(at)[:2])), radius, height)
            if key not in of:
                of[key] = len(marks)
                if isinstance(at, Mobject):  # where it now is, seen from the shape as that now lies
                    x, y = (fold(v) for v in tuple(at.live.get_center())[:2])
                    a, b, c, d, u, v = (node.read_world(k) for k in (0, 1, 4, 5, 12, 13))
                    x, y, area = x - u, y - v, a * d - b * c
                    marks.append(((d * x - c * y) / area, (a * y - b * x) / area, height * size, radius * size))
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
    said: dict = field(repr=False)

    def __deepcopy__(self, memo) -> Light:  # a copy of a shape stands under the same lamps
        return self


def lit(h, lamps: tuple, form, palette, shade, more, edge, grain, brush) -> Light | None:
    from palladion.mobject.effects import _refuse

    shapes = [m for m in h.get_family() if m.node is not None and _paint.takes_gradients(m.node) and not isinstance(m, Lamp)]
    for m in shapes:
        off(m.node)
    if not lamps:
        return None
    if not all(isinstance(lamp, Lamp) for lamp in lamps):
        raise TypeError(f"light comes from lamps, `P.Lamp(candle)`, not from {next(v for v in lamps if not isinstance(v, Lamp))!r}")
    if not shapes:
        if h.node is not None:
            _refuse(h, "light")
        raise NotImplementedError(f"{h!r} has no filled shapes, and light is on shapes: a text or an image has none yet")
    if form is not None and not isinstance(form, Form):
        raise TypeError(f"form= is a `P.Form(...)`, not {form!r}")
    if palette is not None and not isinstance(palette, Palette):
        raise TypeError(f"palette= is a `P.Palette(shade, seam, light, hot)`, not {palette!r}")
    out = Light(lamps, ValueTracker(_number("more light", more, None)), ValueTracker(_number("a light's edge", edge)),
                {"palette": palette and Palette(*(None if c is None else tuple(_one_color("a palette", c)) for c in vars(palette).values())),
                 "shade": tuple(_one_color("the shade", shade))})
    grain, brush = (float(_number(what, v)) for what, v in (("a light's grain", grain), ("its brush", brush)))
    alone, figures = [], []
    for m in shapes:
        if (on := lying(m)) is not None:
            figures.append(on)
            continue
        place = _paint._scene_from_local(m.node, "light", "light the object before it follows, or give it `form=`")
        lines = [] if not isinstance(m.node, Path) or isinstance(m.node.points, tuple) else F.flattened(m.node.verbs, m.node.points)
        a, b, c, d, e, f = place
        alone.append(Placed(m.node, place, [np.stack([a * p[:, 0] + c * p[:, 1] + e, b * p[:, 0] + d * p[:, 1] + f], 1) for p in lines]))
    for body in ([Body(alone)] if alone else []) + bodies(figures):
        if form is None and (odd := next((p for p in body.placed if not p.lines), None)):
            raise NotImplementedError(f"{_paint._named(odd.node)} has no fixed outline to swell into a form: say its form, `set_light(lamp, form=P.Form(...))`")
        light_body(body, form, out, grain, brush)
    return out


class Placed(NamedTuple):
    """A shape of a body: its `node`, its `place` as drawn, which takes its own coordinates to the drawing's, its outline's `lines`
    there, where it bends the net it lies on, and whether it swells besides the whole, which what is painted on it doesn't."""

    node: object
    place: tuple
    lines: list
    rest: RestMesh | None = None
    swells: bool = True


class Body(NamedTuple):
    """Shapes that light takes for one thing. `beside`: more lines that belong to it and aren't lit with it. `relief`: how much
    higher it is at places of the drawing than its outline swelled. `across`: how large the whole is of which it is a part, in its own
    lengths: a painter's brush is as wide on a hand as on a coat."""

    placed: list
    beside: Sequence = ()
    relief: Callable | None = None
    across: float | None = None


def bodies(figures: list) -> list[Body]:
    """Shapes on figures, as the bodies they are (`rig.sheet`)."""
    out, by_body, sizes = [], {}, {}
    if not figures:
        return out
    for on in figures:  # how large each figure is as drawn, and its size in the scene
        if on.points is not None and len(on.points):
            box = sizes.setdefault(id(on.by), [on.by, [], []])
            box[1].append(on.points.min(0)), box[2].append(on.points.max(0))
    for key, (by, low, high) in sizes.items():
        a, b, c, d, _, _ = _paint._scene_from_local(by.node, placed=False)
        sizes[key] = max(abs(a * d - b * c) ** .5, 1e-9), float((np.max(high, 0) - np.min(low, 0)).max())
    across = max((size * long for size, long in sizes.values()), default=1.0)
    for on, rest in zip(figures, nets(figures)):
        place = (float(on.M[0, 0]), float(on.M[1, 0]), float(on.M[0, 1]), float(on.M[1, 1]), float(on.t[0]), float(on.t[1]))
        lines = [] if on.points is None else F.flattened(on.verbs, on.points)
        by_body.setdefault(on.body, {}).setdefault(on.one, (on.by, []))[1].append(Placed(on.path.node, place, lines, rest, on.by._swells(on.path)))
    for ones in by_body.values():
        for one, (by, placed) in ones.items():  # a lid lies on the head that it is drawn for, and what is on no other drawing with each
            beside = [(p.node, p.lines) for p in ones.get((), (by, []))[1]] if one else []
            out.append(Body(placed, beside, by._relief, across / sizes.get(id(by), (1.0, 0))[0]))
    return out


def light_body(body: Body, form: Form | None, said: Light, grain: float, brush: float) -> None:
    """Gives the shapes of one body their light. Without a `form` said by hand they are one swelled from all their outlines."""
    placed = [p for p in body.placed if not p.lines or np.ptp(np.vstack(p.lines), 0).min() > 0]  # a level line holds nothing
    every = [(p.node, p.lines) for p in placed if p.lines] + list(body.beside)
    whole = grid = image = None
    if every:
        points = np.vstack([line for _, lines in every for line in lines])
        grid = F.Grid((*points.min(0), *points.max(0)), 128, 4)
        inside = np.zeros((grid.rows, grid.cols), bool)
        for node, lines in every:
            inside |= grid.inside(lines, bool(getattr(node, "fill_rule", 0)))
        whole = F.swelled(grid, inside)
        if body.relief is not None:
            x, y = np.meshgrid(*grid.middles())
            whole = whole + body.relief(np.stack([x.ravel(), y.ravel()], 1)).reshape(whole.shape)
        if brush > 0 or grain > 0:
            image = F.strokes(grid, whole, across=body.across)
    for node, place, lines, rest, swells in placed:
        node.add(made := form._on(node, place) if form is not None else _swelled(node, place, lines, grid, whole, swells))
        node.add(paint := _painted(node, place, made, said, grid, image, grain, brush))
        node.rest, paint.unit = rest, "user" if rest is None else "rest"


def _swelled(node, place, lines, grid, whole, swells: bool = True) -> FormNode:
    """The whole's swell and some of the shape's own on it, as one picture of heights."""
    p = np.vstack(lines)
    own = F.Grid((*p.min(0), *p.max(0)), 64, 3)
    x, y = own.middles()
    z = grid.seen(whole, x[None, :], y[:, None])
    if swells:
        up = F.swelled(own, own.inside(lines, bool(getattr(node, "fill_rule", 0))))
        z = z + F.share(up.max(), whole.max()) * np.maximum(up, -3 * own.cell)
    inner = _paint._inverse(place)
    size = F.DEPTH * abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
    low, high = float(z.min()), float(max(z.max(), z.min() + 1e-6))
    heights = np.rint((z - low) / (high - low) * 65535).astype(np.uint16)
    piece = FormPiece("picture", (0, 0), heights=heights, size=own.size, low=low * size, high=high * size,
                      place=_paint._through(inner, (1.0, 0.0, 0.0, 1.0, own.x0, own.y0)))
    return FormNode([piece], [(0.0, 0.0, 0.0, 0.0)])


def _light(lamp, name: str, border: tuple, said: Light, grain: float) -> FormLight:
    at, soft, gain, cut, cover = border
    stops = []
    for offset, alpha in _PROFILE:
        s = GradientStop()
        s.offset, s.opacity = offset, alpha * cover
        stops.append(s)
    out = FormLight(lamp._lamp, StopList(*stops), ends=_ENDS, cut=cut, grain=grain)
    out.at, out.softness, out.gain = at - said.more.value, soft * said.edge.value, gain
    out.part, out.of = name, lamp
    return out


def _painted(node, place, made, said: Light, grid, image, grain: float, brush: float) -> FormPaint:
    strokes, reach = None, 0.0
    if image is not None:
        pixels, reach = image
        inner = _paint._inverse(place)
        turn = np.arctan2(inner[1], inner[0])
        if abs(turn) > .05 or inner[0] * inner[3] < inner[1] * inner[2]:  # the way to a mark's middle is along the shape's own axes
            size = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
            x, y = (pixels[..., k].astype(np.float32) - 128 for k in (0, 1))
            way = [np.clip(np.rint(128 + (u * x + v * y) / size / 1.415), 0, 255) for u, v in ((inner[0], inner[2]), (inner[1], inner[3]))]
            pixels, reach = np.dstack([*way, pixels[..., 2:]]).astype(np.uint8), reach * 1.415
        reach *= _MARKS * abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
        node.add(drawn := ImagePaint(pixels))
        strokes = PaintUse(drawn, _paint._through(inner, (grid.size[0], 0.0, 0.0, grid.size[1], grid.x0, grid.y0)), "user")
    key, *others = said.lamps
    grain = _GRAIN * grain if strokes is not None else 0.0
    out = FormPaint(made, *(_light(lamp, "other", _OTHER, said, grain) for lamp in others),
                    *(_light(key, name, border, said, grain) for name, border in _BORDERS.items()),
                    strokes=strokes, reach=reach, share=_SHARE * min(brush, 1.0))
    out.said = said
    return out


def off(node) -> None:
    """Takes the light off a shape's node."""
    paints = [c for c in node.children if isinstance(c, FormPaint)]
    gone = {id(n) for p in paints for n in (p, p.form, p.strokes and p.strokes.node)}
    if any(p.unit == "rest" for p in paints):
        gone.add(id(node.rest))
        node.rest = None
    for c in [c for c in node.children if id(c) in gone]:
        node.children.remove(c)
        c.parent = None


# -- as the package is written ----------------------------------------------------------------------------------------------
def settle(scene) -> None:
    """Has the light on each shape of the core `scene` take the place of the shape's colour, and puts the lamps on it that the
    script didn't."""
    nodes, stack = [], [scene.root]
    while stack:
        nodes.append(n := stack.pop())
        stack.extend(n.children)
    on, kept = {id(n) for n in nodes}, []
    lit_nodes = {id(n) for n in nodes if any(isinstance(c, FormPaint) for c in n.children)}
    for node in nodes if lit_nodes else ():
        if isinstance(node, Morph) and any(id(n) in lit_nodes for n in (node.source, node.target)):
            raise SceneInvalid("a shape with light on it does not turn into another yet, for its form would have to: fade from one to "
                               "the other, `P.FadeOut(a)` and `P.FadeIn(b)`, or take the light off, `a.set_light(None)`", node.site)
    for node in nodes:
        paint = next((c for c in node.children if isinstance(c, FormPaint)), None)
        if paint is None:
            continue
        if node.fill_paint is not None:
            kept.append(_paint._named(node))
            off(node)
            continue
        said = paint.said
        for lamp in said.lamps:
            top = lamp.node
            while top.parent is not None:
                top = top.parent
            if id(top) not in on and top is not scene.root:
                on.add(id(top))
                scene.root.add(top)
            if not lamp.far and isinstance(lamp.node, Path) and not isinstance(lamp.node.points, tuple):
                p = np.asarray(lamp.node.points).reshape(-1, 2)
                x, y = (p.min(0) + p.max(0)) / 2
                lamp._lamp.translation = (float(x), float(y), lamp.front.value)
        _colour(node, paint, said)
        node.fill_paint = PaintUse(paint, unit=paint.unit)
        if node.rest is not None and id(node.rest) not in on:  # its place counts nowhere
            on.add(id(node.rest))
            scene.root.add(node.rest)
    if kept:
        warnings.warn(f"set_light: {', '.join(sorted(set(kept)))} keep their gradient or picture and are not lit: give a shape one "
                      "colour to light it", stacklevel=2)


def _now(node) -> tuple:
    """A node's colour: numbers where it stays."""
    c = node.base("fill_color")
    still = not node.clips("fill_color") and not any(isinstance(v, Expr) for v in c)
    return tuple(map(float, c)) if still else tuple(node.read("fill_color", k) for k in range(3))


def _colour(node, paint, said: Light) -> None:
    palette, made = said.said["palette"], {}

    def of(name: str, lamp) -> tuple:
        given = getattr(palette, name, None)
        if given is not None:
            return given[:3]
        if id(lamp) not in made:
            made[id(lamp)] = F.colours(_now(node), _now(lamp.node), said.said["shade"])
        return made[id(lamp)][name]

    paint.fill_color = of("shade", said.lamps[0])
    for light in paint.children:
        if isinstance(light, FormLight):
            for stop in light.children[0].children:
                stop.fill_color = of(light.part, light.of)
