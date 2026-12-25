"""Light on a drawing (C2, docs/doperpowers/specs/2026-12-24-c2-light-authoring.md): `P.Lamp`, `set_light`, and the forms and
colours an author may say by hand.

`set_light` writes down on the node of each filled shape of an object how it is lit (`Lit`). As the package is written, the
nodes are made of that, for the shape as the script left it (`place`): a form, which nothing says otherwise is the outline
swelled, and over it a paint with its lights (package.fbs Form, FormPaint). Last (`settle`) the paint takes the place of the
shape's colour, gradient or picture, which it holds as what the lamps shine on. So what edits, copies, animates or reads a shape needs
to know nothing of light."""

from __future__ import annotations

import functools
import warnings
from dataclasses import dataclass, field, replace

import numpy as np

from palladion import expr as X
from palladion.core import Form as FormNode
from palladion.core import FormCaster, FormLamp, FormLight, FormPaint, FormPiece, GradientStop, ImagePaint, PaintUse, Path, StopList
from palladion.core.nodes import Morph
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr
from palladion.geometry.arc import Dot
from palladion.mobject.effects import _number, _one_color
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint

from . import form as F

__all__ = ["Lamp", "Palette", "Form", "Ball", "Capsule", "Dent"]

# The key lamp's borders: where each lies in how far a place is turned to the lamp, how wide it is, how strong the lamp must
# be for it (LightGain, cut), and how much it covers.
_BORDERS = {"seam": (-.02, .30, 2.0, 0.0, 1.0), "light": (.20, .24, 2.0, .5, 1.0), "hot": (.80, .20, 1.0, .3, .9)}
_OTHER = (.42, .30, 1.0, 0.0, .6)
_PROFILE = ((0.0, 1.0), (.3, .784), (.7, .216), (1.0, 0.0))  # a smooth step, over _ENDS
_ENDS = (-.3125, .3125)
_GRAIN, _MARKS, _SHARE = 1.1, .6, .55
#: How far the shadow of a part reaches, in thickest radii of what throws it; and as shares of that, how soft its edge is
#: where it begins and how far over the form it is read, under which a part's own swell leaves specks. Then what the edge's
#: softness gains by the way.
SHADOW_REACH, SHADOW_SOFT, SHADOW_LIFT, SHADOW_SPREAD = 3.0, .025, 1 / 24, .25
#: How high over what it lies on a part reaches, in its own swell's; the middle of the least of it at this share of its radius.
SHADOW_STANDS, SHADOW_LIES = 1.2, .2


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
    further round it, by that much of the way from -1, turned from the lamp, to 1, turned to it; `shadow` is how much of the lamps
    its parts take from one another. A copy of the object shares it."""

    lamps: tuple
    more: ValueTracker
    edge: ValueTracker
    shadow: ValueTracker
    said: dict = field(repr=False)

    def shades(self) -> bool:
        """Whether its parts ever take the light from one another."""
        node = self.shadow.node
        v = node.base("value")[0]
        return bool(node.clips("value")) or isinstance(v, Expr) or float(v) > 0

    def __deepcopy__(self, memo) -> Light:  # a copy of a shape stands under the same lamps
        return self


def _empty(node) -> bool:
    """Whether it has no fill: at the end of a compile, whether it never has one."""
    v = node.base("fill_opacity")
    return not isinstance(v, Expr) and float(v) == 0 and not node.clips("fill_opacity")


def lit(h, lamps: tuple, form, palette, shade, more, edge, grain, brush, shadow=0.0, casts=None) -> Light | None:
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
    if form is not None and not isinstance(form, Form):
        raise TypeError(f"form= is a `P.Form(...)`, not {form!r}")
    if palette is not None and not isinstance(palette, Palette):
        raise TypeError(f"palette= is a `P.Palette(shade, seam, light, hot)`, not {palette!r}")
    out = Light(lamps, ValueTracker(_number("more light", more, None)), ValueTracker(_number("a light's edge", edge)),
                ValueTracker(_number("how much of the light a shadow takes", shadow)),
                {"palette": palette and Palette(*(None if c is None else tuple(_one_color("a palette", c)) for c in vars(palette).values())),
                 "shade": tuple(_one_color("the shade", shade))})
    grain, brush = (float(_number(what, v)) for what, v in (("a light's grain", grain), ("its brush", brush)))
    placed = []
    for m in shapes:
        place = _paint._scene_from_local(m.node, "light", "light the object before it follows, or give it `form=`")
        lines = [] if not isinstance(m.node, Path) or isinstance(m.node.points, tuple) else F.flattened(m.node.verbs, m.node.points)
        if not lines and form is None:
            raise NotImplementedError(f"{m!r} has no fixed outline to swell into a form: say its form, `set_light(lamp, form=P.Form(...))`")
        a, b, c, d, e, f = place
        placed.append((m.node, place, [np.stack([a * p[:, 0] + c * p[:, 1] + e, b * p[:, 0] + d * p[:, 1] + f], 1) for p in lines]))
    light_body(placed, form, out, grain, brush, _objects(h, shapes, casts))
    return out


def _objects(h, shapes: list, casts) -> dict:
    """The objects a drawing is made of, by their shapes' nodes: which one, and whether it was named as one that throws a
    shadow (None: nobody said). They are its members, below what holds only one: an arm of a sleeve and a hand is one."""
    while h.node is None and len(h._submobjects) == 1:
        h = h._submobjects[0]
    out = {id(m.node): (0, None) for m in shapes}
    for k, member in enumerate(h._submobjects):
        out.update({id(m.node): (k + 1, None) for m in member.get_family() if id(m.node) in out})
    if casts is not None:
        named = [casts] if isinstance(casts, Mobject) else list(casts)
        out = {n: (k, False) for n, (k, _) in out.items()}
        for k, member in enumerate(named):
            own = [id(m.node) for m in member.get_family() if id(m.node) in out]
            if not own:
                raise ValueError(f"casts= names parts of what is lit, and {member!r} is none, or has no shapes")
            out.update({n: (-k - 1, True) for n in own})
    return out


class Body:
    """Shapes lit as one: each with its node, its place as drawn when it was lit and its outline's lines there. What is worked
    out of them serves every copy. A shape without a fill as the script left it is no part of the body: it is one of its own, if
    something fills it later."""

    def __init__(self, placed: list, alone: bool = False, objects: dict | None = None):
        self.placed, self.alone, self.apart = placed, alone, {}
        self.objects = [(objects or {}).get(id(p[0]), (0, False)) for p in placed]
        self.nodes, self.lines = [p[0] for p in placed], [p[2] for p in placed]
        self.evenodd = [bool(getattr(n, "fill_rule", 0)) for n in self.nodes]
        self.owns: dict = {}
        self.ups: dict = {}
        self.cast: dict = {}  # `limbs` by the order of painting
        self.turned: dict = {}

    @functools.cached_property
    def filled(self) -> list[bool]:
        return [self.alone or not _empty(n) for n in self.nodes]

    def part(self, k: int) -> tuple:
        """The body that the k-th shape is a part of, and which."""
        if self.filled[k]:
            return self, k
        if k not in self.apart:
            self.apart[k] = Body([self.placed[k]], alone=True)
        return self.apart[k], 0

    @functools.cached_property
    def drawn(self) -> bool:
        """Whether an outline is known to swell and to lay brush marks round."""
        return any(lines for lines, filled in zip(self.lines, self.filled) if filled)

    @functools.cached_property
    def grid(self) -> F.Grid:
        every = np.vstack([p for lines, filled in zip(self.lines, self.filled) if filled for p in lines])
        return F.Grid((*every.min(0), *every.max(0)), 128, 4)

    @functools.cached_property
    def whole(self) -> np.ndarray:
        inside = np.zeros((self.grid.rows, self.grid.cols), bool)
        outlines = [(lines, evenodd) for lines, evenodd, filled in zip(self.lines, self.evenodd, self.filled) if filled and lines]
        for lines, evenodd in outlines:
            inside |= self.grid.inside(lines, evenodd)
        return F.swelled(self.grid, inside, outlines)

    def up(self, k: int) -> tuple:
        """The k-th shape swelled by itself: its cells, which are inside, and their heights."""
        if k not in self.ups:
            p = np.vstack(self.lines[k])
            grid = F.Grid((*p.min(0), *p.max(0)), 64, 3)
            inside = grid.inside(self.lines[k], self.evenodd[k])
            self.ups[k] = grid, inside, F.swelled(grid, inside, [(self.lines[k], self.evenodd[k])])
        return self.ups[k]

    def own(self, k: int) -> tuple:
        """The whole's swell and some of the k-th shape's own on it, over that shape alone."""
        if k not in self.owns:
            own, _, z = self.up(k)
            x, y = own.middles()
            z = self.grid.smooth(self.whole, x, y) + F.share(z.max(), self.whole.max()) * np.maximum(z, -3 * own.cell)
            low, high = float(z.min()), float(max(z.max(), z.min() + 1e-6))
            self.owns[k] = own, np.rint((z - low) / (high - low) * 65535).astype(np.uint16), low, high
        return self.owns[k]

    def limbs(self, order: tuple) -> list[list]:
        """For each shape the capsules that throw its shadow, over the drawing as it was lit: (x, y, height, radius) at both
        ends. They lie on the forms of what was drawn before, at the highest within the shape's thickness (a neck goes over the
        collar, and not down to where the coat ends), and are as high as the shape's own swell. None has what is as thin as a line, nor, unless it was
        named, what lies by itself on what was drawn before it: a cheek, a spot, a fold."""
        if (known := self.cast.get(order)) is not None:
            return known
        out, below = [[] for _ in self.lines], np.zeros((self.grid.rows, self.grid.cols), bool)
        ids, top = [of for of, _ in self.objects], self.whole.astype(np.float64)
        x, y = self.grid.middles()
        for k in order:
            lines, evenodd, filled, (of, named) = self.lines[k], self.evenodd[k], self.filled[k], self.objects[k]
            ways = []
            if filled and lines:
                inside = self.grid.inside(lines, evenodd)
                lies = ids.count(of) == 1 and (below & inside).sum() >= .97 * inside.sum()
                if named or named is None and not lies:
                    own, held, z = self.up(k)
                    ways = [[(a, b, r, float(own.seen(z, np.array(a), np.array(b)))) for a, b, r in way] for way in F.limbs(own, held)]
                    thick = max((r for way in ways for *_, r, _ in way), default=0)
                    if thick < F.NONE * self.whole.max():
                        ways = []
                    else:
                        floor = F.held(self.grid, top, thick)
            on = lambda a, b: F.DEPTH * max(float(self.grid.seen(floor, np.array(a), np.array(b))), 0)  # noqa: E731, B023
            out[k] = [[(a, b, on(a, b) + max(SHADOW_STANDS * h - r, SHADOW_LIES * r), r) for a, b, r, h in way] for way in ways]
            if filled and lines:
                below |= inside
                own, z, low, high = self.own(k)
                top = np.where(inside, own.seen(low + z * ((high - low) / 65535), x[None, :], y[:, None]), top)
        self.cast[order] = out
        return out

    @functools.cached_property
    def image(self) -> tuple:
        return F.strokes(self.grid, self.whole)

    def strokes(self, inner: tuple) -> tuple:
        """The brush marks for a shape whose own coordinates `inner` takes the drawing's to, and how far they lead there: the way
        to a mark's middle is along the shape's own axes."""
        (pixels, reach), (a, b, c, d) = self.image, inner[:4]
        far = max(abs(a) + abs(c), abs(b) + abs(d))
        if a > 0 and max(abs(b), abs(c), abs(a - d)) < 1e-3 * far:
            return pixels, reach * a
        turn = tuple(round(v / far, 3) for v in (a, b, c, d))
        if turn not in self.turned:
            x, y = (pixels[..., k].astype(np.float32) - 128 for k in (0, 1))
            way = [np.clip(np.rint(128 + u * x + v * y), 0, 255) for u, v in (turn[::2], turn[1::2])]
            self.turned[turn] = np.dstack([*way, pixels[..., 2:]]).astype(np.uint8)
            self.turned[turn].setflags(write=False)
        return self.turned[turn], reach * far


@dataclass(eq=False)
class Lit:
    """How a node is lit, written on it as `lit`: as part `k` of `body`, its form the swell of that or `form`. `place` took its
    own coordinates to the drawing's when it was lit, and `verbs` and `points` were its outline then."""

    body: Body
    k: int
    place: tuple
    verbs: object
    points: object
    lamps: tuple
    form: Form | None
    said: Light
    grain: float
    brush: float
    figure: object = None  # the same for the shapes of one drawing, and another for those of a copy

    def under(self, memo: dict) -> Lit:
        """It on a copy that `memo` made: lit by the lamps copied with it, and by the same ones where they weren't."""
        lamps = tuple(memo.get(id(lamp), lamp) for lamp in self.lamps)
        figure = memo.setdefault(("figure", id(self.figure)), object())
        return replace(self, lamps=lamps, form=self.form and self.form._under(memo), figure=figure)

    def now(self, node) -> tuple:
        """The map from the node's own coordinates to the drawing's as it was lit. An edit since, or a copy placed elsewhere,
        has moved its points."""
        points = getattr(node, "points", None)
        if points is self.points or self.points is None:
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


_ANY = False  # whether anything was ever lit here


def light_body(placed: list, form: Form | None, said: Light, grain: float, brush: float, objects: dict | None = None) -> None:
    """Lights the shapes of one body: for each its node, its place as drawn (which takes its own coordinates to the drawing's)
    and its outline's lines there. Without a `form` of their own they are one body swelled from all their outlines. It is only
    written down: a shape may be moved, scaled, turned or copied after."""
    global _ANY
    placed = [p for p in placed if not p[2] or np.ptp(np.vstack(p[2]), 0).min() > 0]  # a level line holds nothing
    body, figure, _ANY = Body(placed, objects=objects), object(), True
    for k, (node, place, _) in enumerate(placed):
        node.lit = Lit(body, k, place, getattr(node, "verbs", None), getattr(node, "points", None), said.lamps, form, said, grain, brush, figure)


def _swelled(body: Body, k: int, inner: tuple) -> FormNode:
    """The swell of the k-th shape, as one picture of heights."""
    grid, heights, low, high = body.own(k)
    size = F.DEPTH * abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
    piece = FormPiece("picture", (0, 0), heights=heights, size=grid.size, low=low * size, high=high * size,
                      place=_paint._through(inner, (1.0, 0.0, 0.0, 1.0, grid.x0, grid.y0)))
    return FormNode([piece], [(0.0, 0.0, 0.0, 0.0)])


def _light(lamp, name: str, border: tuple, said: Light, grain: float) -> FormLight:
    at, soft, gain, cut, cover = border
    color = getattr(said.said["palette"], name, None)
    stops = []
    for offset, alpha in _PROFILE:
        s = GradientStop()
        s.offset, s.opacity = offset, alpha * cover
        if color is not None:
            s.fill_color = color[:3]
        stops.append(s)
    out = FormLight(lamp._lamp, StopList(*stops), ends=_ENDS, cut=cut, grain=grain, on_base=F.ON_BASE[name] if color is None else None)
    out.at, out.softness, out.gain = at - said.more.value, soft * said.edge.value, gain
    return out


def _made(node) -> None:
    """Gives a node the nodes of its light."""
    lit = node.lit
    (body, k), said, place = lit.body.part(lit.k), lit.said, lit.now(node)
    inner = _paint._inverse(place)
    form = lit.form._on(node, place) if lit.form is not None else _swelled(body, k, inner)
    strokes, reach = None, 0.0
    node.add(form)
    if (lit.brush > 0 or lit.grain > 0) and body.drawn:
        pixels, reach = body.strokes(inner)
        node.add(drawn := ImagePaint(pixels))
        grid = body.grid
        strokes = PaintUse(drawn, _paint._through(inner, (grid.size[0], 0.0, 0.0, grid.size[1], grid.x0, grid.y0)), "user")
    key, *others = lit.lamps
    grain = _GRAIN * lit.grain if strokes is not None else 0.0
    node.add(paint := FormPaint(form, *(_light(lamp, "other", _OTHER, said, grain) for lamp in others),
                                *(_light(key, name, border, said, grain) for name, border in _BORDERS.items()),
                                strokes=strokes, reach=_MARKS * reach, share=_SHARE * min(lit.brush, 1.0)))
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


def place(core, compiler) -> None:
    """Makes the light of what a compile begins with, and puts the lamps on the scene that nothing else does."""
    if not _ANY:
        return
    from palladion.mobject.membership import reachable

    lit = [n for n in _under(core.root, *compiler.outside()) if n.__dict__.get("lit") is not None]
    if not lit:
        return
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


def settle(core) -> None:
    """Has the light on each shape take the place of the shape's colour."""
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
        if node.fill_paint is not None and node.lit.said.said["palette"] is not None:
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
            lamp._lamp.fill_color = _now(lamp.node)
        palette = paint.by.said.said["palette"]
        if palette is None:
            paint.fill_color, own = _now(node), node.fill_paint
            if own is not None:  # it lies as it did on the shape
                paint.base_paint = own if not callable(own.place) else replace(own, place=lambda _, own=own, node=node: own.placed(node))
            paint.shade, paint.shade_sheen = paint.by.said.said["shade"], F.SHADE_SHEEN
        else:
            paint.fill_color = palette.shade[:3]
            for light in (c for c in paint.children if isinstance(c, FormLight) and c.on_base is not None):
                # Another lamp shines on the shape's own colour, which the palette's shade has taken the place of.
                color = tuple(map(fold, F.shone_on(_now(node), light.lamp.fill_color, light.on_base)))
                light.on_base = None
                for stop in light.children[0].children:
                    stop.fill_color = color
        node.fill_paint = PaintUse(paint)
    _cast(core, [n for n in nodes if id(n) in lit and n.fill_paint is not None and isinstance(n.fill_paint.node, FormPaint)])
    if bare := [_paint._named(n) for said, n in bare.items() if said not in shone]:
        warnings.warn(f"set_light: {', '.join(sorted(bare))} never has a fill, and light is on what is filled: give it `fill_opacity=1`",
                      stacklevel=2)
    if kept:
        warnings.warn(f"set_light: {', '.join(sorted(set(kept)))} keep their gradient or picture and are not lit, for the palette has "
                      "all colours of the light: leave `palette=` out, and the lamps shine on what is there", stacklevel=2)


def _cast(core, nodes: list) -> None:
    """Has the parts of each lit drawing take the lamps from those drawn before them."""
    figures: dict = {}
    for node in nodes:
        lit = node.lit
        if lit.body.filled[lit.k] and lit.body.drawn and lit.said.shades() and any(not lamp.far for lamp in lit.lamps):
            figures.setdefault((id(lit.body), id(lit.figure)), []).append(node)
    for parts in figures.values():
        body = parts[0].lit.body
        z = [n.base("z_index") for n in parts]
        if any(n.clips("z_index") or isinstance(v, Expr) for n, v in zip(parts, z)):
            warnings.warn("set_light: a part of a lit drawing comes to lie over or under another later on (z_index), and their shadows "
                          "on one another go by how they lie at first: leave them out, `shadow=0`, or light that part by itself", stacklevel=2)
        parts = [n for _, n in sorted(zip(z, parts), key=lambda p: (0 if isinstance(p[0], Expr) else float(p[0]), p[1].lit.k))]
        limbs = body.limbs(tuple(n.lit.k for n in parts))
        thrown = []  # by what has been met so far, from the front: the node, its object, its form, how thick it is, its box, and what moves it
        for i, node in reversed(list(enumerate(parts))):
            k, inner = node.lit.k, _paint._inverse(node.lit.now(node))
            size, own = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5, body.objects[k][0]
            p, moved = np.vstack(body.lines[k]) if body.lines[k] else None, _moved(node)
            box = None if p is None else (p.min(0), p.max(0))
            others = [(caster, thick) for of, caster, thick, at, by in thrown
                      if of != own and (by != moved or box is None or _near(box, at, (SHADOW_REACH + 1) * thick))]
            if others:
                paint, reach = node.fill_paint.node, SHADOW_REACH * max(thick for _, thick in others) * size
                if _top(node.lit.said.shadow.node) is not core.root:  # nothing read it before
                    core.root.add(node.lit.said.shadow.node)
                paint.casters, paint.shadow = tuple(c for c, _ in others), (reach, reach * SHADOW_SOFT, reach * SHADOW_LIFT, SHADOW_SPREAD)
                for light in (c for c in paint.children if isinstance(c, FormLight)):
                    if any(light.lamp is lamp._lamp and not lamp.far for lamp in node.lit.lamps):
                        light.shadowed = node.lit.said.shadow.value
            if any(body.objects[n.lit.k][0] != own for n in parts[:i]) and (ways := limbs[k]):  # something lies under it
                a, b, c, d, e, f = inner
                marks = [(a * x + c * y + e, b * x + d * y + f, z * size, r * size) for way in ways for x, y, z, r in way]
                node.add(form := FormNode([FormPiece("capsule", (2 * m, 2 * m + 1), flat=F.DEPTH) for m in range(len(ways))], marks))
                thrown.append((own, FormCaster(node, form, filled=True), max(r for way in ways for *_, r in way), box, moved))


def _moved(node) -> tuple:
    """The nodes from it upwards that move, turn or grow: what these are the same of stays where it is beside one another."""
    out = []
    while node is not None:
        if any(node.clips(p) or any(isinstance(v, Expr) for v in np.atleast_1d(np.asarray(node.base(p), object)))
               for p in ("translation", "rotation", "scale")) or isinstance(node, Path) and isinstance(node.points, tuple):
            out.append(id(node))
        node = node.parent
    return tuple(out)


def _near(a: tuple, b: tuple, far: float) -> bool:
    return bool((np.maximum(a[0] - b[1], b[0] - a[1]) < far).all())


def _now(node) -> tuple:
    """A node's colour: numbers where it stays."""
    c = node.base("fill_color")
    still = not node.clips("fill_color") and not any(isinstance(v, Expr) for v in c)
    return tuple(map(float, c)) if still else tuple(node.read("fill_color", k) for k in range(3))

