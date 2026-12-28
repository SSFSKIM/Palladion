"""Light on a drawing (C2, docs/doperpowers/specs/2026-12-24-c2-light-authoring.md): `set_light`, and the forms and
colours an author may say by hand. The lamps are in `lamp.py`, with the light they are on solids.

`set_light` writes down on the node of each filled shape of an object how it is lit (`Lit`). As the package is written, the
nodes are made of that, for the shape as the script left it (`place`): a form, which nothing says otherwise is the outline
swelled, and over it a paint with its lights (package.fbs Form, FormPaint). Last (`settle`) the paint takes the place of the
shape's colour, gradient or picture, which it holds as what the lamps shine on. So what edits, copies, animates or reads a shape needs
to know nothing of light."""

from __future__ import annotations

import functools
import itertools
import math
import warnings
from dataclasses import dataclass, field, replace
from operator import sub
from typing import Callable, Container, Hashable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Form as FormNode
from palladion.core import FormCaster, FormLamp, FormLight, FormPaint, FormPiece, GradientStop, Group, ImagePaint, PaintUse, Path, SoftPicture, StopList
from palladion.core.nodes import MIXES, Flex, Grid
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr, call_site
from palladion.ground import Surface
from palladion.ir import schema_fb as fb
from palladion.mobject.copying import once
from palladion.mobject.effects import _number, _one_color
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint
from palladion.rig.points import Place
from palladion.rig.sheet import Laid, Lying, _keeper, _top, at_rest, bring, changes, cuts, lying, ride

from . import form as F
from . import lamp as _lamp
from .lamp import Lamp
from .through import Stood, _plain, _thick

__all__ = ["Lamp", "Palette", "Form", "Ball", "Capsule", "Dent", "Flat", "Hollow"]

# The key lamp's borders: where each lies in how far a place is turned to the lamp, how wide it is, how strong the lamp must
# be for it (LightGain, cut), and how much it covers.
_BORDERS = {"seam": (-.02, .30, 2.0, 0.0, 1.0), "light": (.20, .24, 2.0, .5, 1.0), "hot": (.80, .20, 1.0, .3, .9)}
_OTHER = (.42, .30, 1.0, 0.0, .6)
# The thin edge of a far lamp where a form turns away from who looks, between these two of 1 less how far it is turned to him.
_RIM, _TURNED = (.62, .22, 1.0, 0.0, .62), (.36, .72)
_PROFILE = ((0.0, 1.0), (.3, .784), (.7, .216), (1.0, 0.0))  # a smooth step, over _ENDS
_ENDS = (-.3125, .3125)
_GRAIN, _MARKS, _SHARE = 1.1, .8, .62
_TEARS = .45  # by how much more of a mark's number counts where borders are torn whole
#: How far the shadow of a part reaches, in thickest radii of what throws it; and as shares of that, how soft its edge is
#: where it begins and how far over the form it is read, under which a part's own swell leaves specks. Then what the edge's
#: softness gains by the way.
SHADOW_REACH, SHADOW_SOFT, SHADOW_LIFT, SHADOW_SPREAD = 3.0, .025, 1 / 24, .25
#: How high over what it lies on a part reaches, in its own swell's; the middle of the least of it at this share of its radius.
SHADOW_STANDS, SHADOW_LIES = 1.2, .2
#: How blurred the rim of a hollow is at its floor, a Gaussian's width as a share of the depth.
RIM_SOFT = .12
#: A mouth is no pot: light falls into it from all of its opening, and its walls give some of it on. So its lips take so much of a lamp's light from what lies in
#: it, and the edge of their shadow is about as wide as it is deep: a Gaussian's width as a share of the depth.
LIPS_TAKE, LIPS_SOFT = .5, .4
#: How much of what lights the shade is left where none of the lamps' light reaches: into a hollow it comes from every side.
HOLLOW = .4
#: What lies in a layer over another, hair over a brow, throws its outline there: how high over it at this share of how much farther out it is
#: said to be, and how blurred by the way there, a Gaussian's width as a share of that height; and how far that goes at the most, and is
#: seen, in such heights.
LAYER_LIES, LAYER_BLUR, LAYER_FAR, LAYER_REACH = .4, .12, 1.5, 5.0
#: What throws its outline, as a sheet of paper does, lies this share of how large it is over what is under it.
SHEET_LIES = .04
# Of an image of marks: as many pixels as the brush's size is long, but no more than a frame of 4K shows of it, and some even so.
_PIXELS, _HAIRS, _LINES, _LEAST = 1400, 1024, 2160, 16
_BLANK = np.zeros((1, 1, 4), np.uint8)
# A level form is a ball so large, in the drawing's lengths, that is squashed to this height: over ten of them it is level to a millionth.
_FAR, _LEVEL = 1000.0, .1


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
    """How light lies on something: how wide its borders are, how rough, how much they go along brush marks, how much they end in
    whole ones, and how wide the seam shows between shade and light. `hairs`: they break up in fine hairs, and not in the marks of a
    brush."""

    edge: float = 1.0
    grain: float = .8
    brush: float = .7
    torn: float = .6
    seam: float = .22
    hairs: bool = False


#: What a painter does on each, for `set_light(stuff=)`: calm wide borders on skin, so that an arm is round, red in between, and
#: on cloth narrow ones, all in marks.
STUFFS = {"skin": Stuff(2.0, .35, .15, .1, .25), "hair": Stuff(1.0, 1.0, .9, .8), "cloth": Stuff(.85, 1.0, 1.0, .8),
          "fur": Stuff(1.0, 1.0, .9, .8, hairs=True)}
#: And on what is level, unless its stuff is said: a wall's marks are as large as the wall, and would tear up what falls on it.
_WALL = Stuff(1.4, .45, .2, .12)
#: On what lies in a space nothing: marks are laid as we look at the picture, and would lie on a floor as if it stood up. And its borders are
#: as wide as light goes evenly from one tone to the next, for a plane is turned to a lamp alike all over.
_LAID = Stuff(2.2, 0.0, 0.0, 0.0)
#: The most round limbs that a thing on a ground throws the shadow of besides its picture.
STAND_LIMBS = 20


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

    #: Whether what has it throws a shadow on what lies under it.
    _throws = True
    _lies = False  # on a plane that is no picture's own

    def _on(self, node, place, body: Body, k: int) -> FormNode:
        """It on a shape, the k-th of `body`, whose own coordinates `place` takes to the scene's."""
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


class Flat(Form):
    """The form of a wall, a floor, a sheet of paper: level, `height` over the picture, or behind it where that is below 0. Without it
    a rectangle swells as a cushion does."""

    _throws = False

    def __init__(self, height=0.0):
        self.pieces, self.melt, self.height = (), 0.0, _number("how high a flat form lies", height, None)

    def _under(self, memo: dict) -> Flat:
        return self

    def _on(self, node, place, body: Body, k: int) -> FormNode:
        inner = _paint._inverse(place)
        size = _size_of(inner)
        return FormNode([FormPiece("capsule", (0, 0), flat=_LEVEL / _FAR)], [(inner[4], inner[5], self.height * size - _LEVEL * size, _FAR * size)])


class Hollow(Form):
    """The form of an opening, a mouth, a niche, a pot from above: what has it goes in there, `depth` deep at its deepest, with a round
    floor. Less light reaches it the deeper it is for its width, as `set_light(share=)` says it by hand."""

    _throws = False

    def __init__(self, depth):
        self.pieces, self.melt, self.depth = (), 0.0, _number("how deep a hollow is", depth)
        if is_expr(self.depth):
            raise NotImplementedError("a hollow's depth doesn't change yet: give it a number, and have how much light reaches it change, `set_light(share=...)`")

    def _under(self, memo: dict) -> Hollow:
        return self

    def _on(self, node, place, body: Body, k: int) -> FormNode:
        return _swelled(body.sunk(k, k, self.depth), _paint._inverse(place))


from .ground import (CRISP, STILL, Floor, Lights, OnSurface, Shadow, Sheet, Standing, Thing, alike, applied, begins_at, grown, hang,  # noqa: E402  (a form as those above)
                     lit_places, maps_of, on_sheet, pictured, sheeted, shone, things)
from . import depth  # noqa: E402
from .ground import _drawn as _parts  # noqa: E402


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
    shade: tuple = field(repr=False)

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
    if isinstance(v, Surface) and v.ground.below is not None:
        from palladion.ground import Ground

        if not isinstance(v, Ground):
            raise NotImplementedError("form=: a wall of a ground in the world is what stands there, `wall.stand_on(ground, at=(0, 14))`, lit with `form=P.Flat()`")
        return depth.OnPlane(v)
    if isinstance(v, Surface):
        return OnSurface(v)
    if v is not None and not isinstance(v, Form):
        raise TypeError(f"form= is a `P.Form(...)`, a `P.Ground(...)` or a wall of it, or one for each colour, `{{\"#c98a5a\": P.Form(...)}}`, not {v!r}")
    return v


def _palette(v) -> Palette | None:
    if v is not None and not isinstance(v, Palette):
        raise TypeError(f"palette= is a `P.Palette(shade, seam, light, hot)`, or one for each colour, `{{\"#c98a5a\": P.Palette(...)}}`, not {v!r}")
    return v and Palette(*(None if c is None else tuple(_one_color("a palette", c)) for c in vars(v).values()))


def _stuff(v) -> Stuff | None:
    if v is not None and (not isinstance(v, str) or v not in STUFFS):
        raise ValueError(f"stuff= is one of {', '.join(map(repr, STUFFS))}, or one for each colour, `{{\"#c98a5a\": \"skin\"}}`, not {v!r}")
    return None if v is None else STUFFS[v]


def _as_known(m) -> Stuff:
    """What a shape is by itself: a head knows its skin from its hair."""
    by = getattr(m, "_bent", None) and m._bent.by()
    return STUFFS.get(by and by._stuff(m), Stuff())


def _shapes(h) -> list:
    return [m for m in h.get_family() if m.node is not None and _paint.takes_gradients(m.node) and not isinstance(m, Lamp)]


def lit(h, lamps: tuple, form, palette, shade, more, edge, grain, brush, torn, stuff, shadow=0.0, casts=None) -> Light | None:
    from palladion.mobject.effects import _refuse

    shapes = _shapes(h)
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
    unsaid = {id(m.node) for m, s in zip(shapes, said[2]) if s is None}
    said = {id(m.node): (a, b, c or (_LAID if isinstance(a, OnSurface) else _WALL if isinstance(a, Flat) else _as_known(m))) for m, a, b, c in zip(shapes, *said)}
    out = Light(lamps, ValueTracker(_number("more light", more, None)), ValueTracker(_number("a light's edge", edge)),
                ValueTracker(_number("how much of the light a shadow takes", shadow)), tuple(_one_color("the shade", shade)))
    named = [] if casts is None else [casts] if isinstance(casts, Mobject) else list(casts)
    grain, brush, torn = (float(_number(what, v)) for what, v in (("a light's grain", grain), ("its brush", brush), ("how torn its borders are", torn)))
    objects, others = _objects(h, shapes, None if casts is None else named)
    level = {id(m.node) for m in shapes if isinstance(said[id(m.node)][0], Flat)}  # a wall is no part of the body that stands before it
    bodies = [body for some in ([m for m in shapes if id(m.node) not in level], *([m] for m in shapes if id(m.node) in level)) if some for body in _as_drawn(some, objects)]
    if odd := next((p for body in bodies for p in body.placed if not p.lines and (said[id(p.node)][0] is None or isinstance(said[id(p.node)][0], Hollow))), None):
        raise NotImplementedError(f"{_paint._named(odd.node)} has no fixed outline to swell into a form: say its form, `set_light(lamp, form=P.Form(...))`")
    light_bodies(bodies, said, out, grain, brush, torn, others)
    for m in shapes:
        if (on := m.node.__dict__.get("lit")) is not None:
            on.named, on.stuffed = tuple(_parts(v.get_family()) for v in named), id(m.node) not in unsaid
    if named and any(isinstance(a, OnSurface) for a, *_ in said.values()):
        stand = things(named, _lies)
        for m in shapes:
            if isinstance((on := m.node.__dict__.get("lit")) and on.form, OnSurface):  # what has no width or no height is no part of a body
                on.things = stand
    return out


def _lies(h) -> tuple:
    """The shapes of what throws a shadow, each as it lies."""
    return _lies_of(_shapes(h))


def _lies_of(shapes) -> tuple:
    every = [m for m in shapes if _paint.takes_gradients(m.node) and not isinstance(m, (Lamp, Place)) and not _empty(m.node)]
    bodies = _as_drawn(every, {id(m.node): (0, True) for m in every}, whole=True) if every else []
    return tuple((p.node, Lit(body, k, p.place, *_outline(p.node))) for body in bodies for k, p in enumerate(body.placed) if p.lines)


def reached(h, share) -> None:
    """Says how much of the light reaches the shapes of an object, whatever they are or will be lit by. A shape keeps what is said of
    itself alone, and what is said of more, one times the other."""
    from palladion.mobject.effects import _refuse

    share = _number("the share of the light that reaches it", share)
    if isinstance(h, Place):
        raise NotImplementedError(f"{h!r} is a place, and nothing is drawn by it: say `share=` of what is drawn there, as of "
                                  "`face[\"mouth inside\"]`, `face[\"tongue\"]` and `face[\"teeth\"]`")
    if not (shapes := [m for m in _shapes(h) if not isinstance(m, Place)]):
        if h.node is not None:
            _refuse(h, "light")
        raise NotImplementedError(f"{h!r} has no shapes, and light is on shapes: a text or an image has none yet")
    for m in shapes:
        own, whole = m.node.__dict__.get("light_share", (None, 1.0))
        m.node.light_share = (share, whole) if m is h and len(shapes) == 1 else (own, share)


def gave(h, gives) -> None:
    """Says how much of its light a surface gives back to the room it is in, or each of an object's, as `reached` says a share."""
    from palladion.mobject.effects import _refuse

    gives = _number("how much of its light it gives back", gives)
    if not (shapes := [m for m in _shapes(h) if not isinstance(m, Place)]):
        if h.node is not None:
            _refuse(h, "light")
        raise NotImplementedError(f"{h!r} has no shapes, and light is on shapes: a text or an image has none yet")
    for m in shapes:
        own, whole = m.node.__dict__.get("light_gives", (None, None))
        m.node.light_gives = (gives, whole) if m is h and len(shapes) == 1 else (own, gives)


def _share_of(node):
    """How much of the light reaches a shape; None where all of it does."""
    own, whole = node.__dict__.get("light_share", (None, 1.0))
    if own is None:
        lit = node.__dict__.get("lit")
        own = 1.0 if lit is None or lit.sunk is None else lit.body.open(lit.k, *lit.sunk)
    share = own * whole
    return share if is_expr(share) or share != 1 else None


def _objects(h, shapes: list, casts) -> tuple[dict, list[Lit]]:
    """The objects a drawing is made of, by their shapes' nodes: which one, and whether it was named as one that throws a
    shadow (None: nobody said). They are its members, below what holds only one: an arm of a sleeve and a hand is one. And
    what else was named, which isn't part of the drawing."""
    while h.node is None and len(h._submobjects) == 1:
        h = h._submobjects[0]
    out, others = {id(m.node): (0, None) for m in shapes}, []
    for k, member in enumerate(h._submobjects):
        out.update({id(m.node): (k + 1, None) for m in member.get_family() if id(m.node) in out})
    if casts is not None:
        out = {n: (k, False) for n, (k, _) in out.items()}
        for k, member in enumerate(casts):
            every = _shapes(member) if isinstance(member, Mobject) and not isinstance(member, Place) else []  # a joint is only a place
            if not every:
                raise ValueError(f"casts= names what throws a shadow, and {member!r} has no shapes")
            out.update({id(m.node): (-k - 1, True) for m in every if id(m.node) in out})
            if apart := [m for m in every if id(m.node) not in out]:
                bodies = _as_drawn(apart, {id(m.node): (0, True) for m in apart}, whole=True)
                others += [Lit(body, k, p.place, *_outline(p.node)) for body in bodies for k, p in enumerate(body.placed)]
    return out, others


def _as_drawn(shapes: list, objects: dict, whole: bool = False) -> list[Body]:
    """The bodies that shapes are, as they stand; `whole`: those that lie on no figure are one thing."""
    number = _begins([m.node for m in shapes])
    lies = [lying(m, number) for m in shapes]
    alone, figures = [], [on for on in lies if on is not None]
    for node in (m.node for m, on in zip(shapes, lies) if on is None):
        a, b, c, d, e, f = begins_at(node, "light", "light the object before it follows", number=number)
        lines = [] if not isinstance(node, Path) or isinstance(node.points, tuple) else F.flattened(node.verbs, node.points)
        placed = [np.stack([a * p[:, 0] + c * p[:, 1] + e, b * p[:, 0] + d * p[:, 1] + f], 1) for p in lines]
        if lines and not _holds(np.vstack(placed)) and _holds(np.vstack(lines)):  # of no size yet, by no value that says when it has one
            a, b, c, d, placed = 1.0, 0.0, 0.0, 1.0, [p + (e, f) for p in lines]
        alone.append(Placed(node, (a, b, c, d, e, f), placed))
    return ([Body(alone, thing="whole" if whole else None, objects=objects)] if alone else []) + _bodies(figures, number, objects)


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
    outline's `lines` there, whether it swells besides the whole, which what is painted on it doesn't, and whether it throws a shadow;
    `layer`: of what is laid on one another on a figure, which it is of."""

    node: object
    place: tuple
    lines: list
    swells: bool = True
    throws: bool = True
    layer: Laid | None = None


class Body:
    """Shapes lit as one. What is worked out of them serves every copy. `beside`: the lines of more that belong to it and aren't lit
    with it, each with whether it fills by even and odd. `relief`: how much higher it is at places of the drawing than its outline
    swelled. `across`: how large the whole is of which it is a part, in its own lengths: a painter takes a smaller brush for a hand
    than for the coat, but not one as much smaller as the hand is. `scale`: how large such a length is in the scene. `fine`: how many
    pixels a frame of 4K has to it where it is seen the largest (`_look`). `thing`: what it is a part of that throws one shadow, a limb
    or a head with all that is on it; None for a drawing of several `objects` (`_objects`), each of which throws its own. `turns`: the
    drawings it is on that are seen in turn (`rig.sheet.Lying`).

    A shape without a fill as the script left it is no part of the body: it is one of its own, if something fills it later."""

    def __init__(self, placed: Sequence[Placed], beside: Sequence = (), relief: Callable | None = None, across: float | None = None, scale: float = 1.0, alone: bool = False,
                 thing: Hashable = None, objects: dict | None = None, turns: tuple = ()):
        self.placed = [p for p in placed if not p.lines or _holds(np.vstack(p.lines))]
        self.nodes, self.lines = [p.node for p in self.placed], [p.lines for p in self.placed]
        self.evenodd = [_evenodd(n) for n in self.nodes]
        self.beside, self.relief, self.across, self.scale = beside, relief, across, scale
        self.fine = scale * _LINES / 8
        self.alone, self.apart = alone, {}
        self.turns = turns
        self.thing, self.objects = thing, [(objects or {}).get(id(n), (0, False)) for n in self.nodes]
        self.owns: dict = {}
        self.ups: dict = {}
        self.images: dict = {}
        self.fits: dict = {}
        self.cast: dict = {}  # `limbs` by the order of painting
        self.covers: dict = {}  # `holds` by the shapes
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
        for lines, evenodd in self.outlines:
            out |= self.grid.inside(lines, evenodd)
        return out

    @functools.cached_property
    def outlines(self) -> list[tuple]:
        return [*((lines, evenodd) for lines, evenodd, filled in zip(self.lines, self.evenodd, self.filled) if filled and lines), *self.beside]

    @functools.cached_property
    def whole(self) -> np.ndarray:
        z = F.swelled(self.grid, self.inside, self.outlines)
        if self.relief is not None:
            x, y = np.meshgrid(*self.grid.middles())
            z = z + self.relief(np.stack([x.ravel(), y.ravel()], 1)).reshape(z.shape)
        return z

    def up(self, k: int) -> tuple:
        """The k-th shape swelled by itself: its cells, which are inside, and their heights."""
        if k not in self.ups:
            p = np.vstack(self.lines[k])
            grid = F.Grid((*p.min(0), *p.max(0)), 64, 3)
            inside = grid.inside(self.lines[k], self.evenodd[k])
            self.ups[k] = grid, inside, F.swelled(grid, inside, [(self.lines[k], self.evenodd[k])])
        return self.ups[k]

    @functools.cached_property
    def plain(self) -> tuple:
        """The whole's heights, over all of it."""
        return self.grid, *_numbers(self.whole)

    def own(self, k: int) -> tuple:
        """The whole's swell and some of the k-th shape's own on it, over that shape alone. What is painted on it has the whole's,
        over all of it: a mouth opens past the place it had as it was lit."""
        if not self.placed[k].swells:
            return self.plain
        if k not in self.owns:
            own, _, up = self.up(k)
            z = self.grid.smooth(self.whole, *own.middles())
            z = z + F.share(up.max(), self.whole.max()) * np.maximum(up, -3 * own.cell)
            self.owns[k] = own, *_numbers(z)
        return self.owns[k]

    def filled_by(self, k: int) -> bool:
        """Whether the capsules that stand for the k-th shape where it throws a shadow fill it, or a fern, a railing, a wheel is as flat as paper."""
        if k not in self.fits:
            grid, inside, _ = self.up(k)
            self.fits[k] = F.unlike(grid, inside, F.limbs(grid, inside)) <= F.UNLIKE
        return self.fits[k]

    def sunk(self, k: int, j: int, depth: float) -> tuple:
        """The k-th shape's heights in a hollow that the j-th is, `depth` deep: the floor's, and for another than that one its own swell on it."""
        if (key := (k, j, depth)) not in self.owns:
            (grid, _, up), (over, _, own) = self.up(k), self.up(j)
            x, y = grid.middles()
            z = -depth / F.DEPTH * over.seen(np.maximum(own, -3 * over.cell), x[None, :], y[:, None]) / max(own.max(), 1e-9)
            if k != j:
                z = z + F.share(up.max(), own.max()) * np.maximum(up, -3 * grid.cell)
            self.owns[key] = grid, *_numbers(z)
        return self.owns[key]

    def open(self, k: int, j: int, depth: float) -> float:
        """How much of the light from all round comes in to the k-th shape's middle, in a hollow that the j-th is: what the opening is of all
        that a place there looks out on, each way counting by how steeply it comes down."""
        grid, z, low, high = self.sunk(k, j, depth)
        (over, inside, _), up = self.up(j), self.up(k)[2]
        row, col = np.unravel_index(up.argmax(), up.shape)
        deep = -F.DEPTH * (low + z[row, col] * (high - low) / 65535)
        if deep < 2 * over.cell:
            return 1.0
        (x, y), (us, vs) = over.middles(), grid.middles()
        away = (x[None, :] - us[col]) ** 2 + (y[:, None] - vs[row]) ** 2
        return min(float((inside * deep ** 2 / (deep ** 2 + away) ** 2).sum()) * over.cell ** 2 / math.pi, 1.0)

    @functools.cached_property
    def ground(self) -> tuple:
        """The heights of what is seen of it, on which lies what stands before it."""
        return self.grid, *_numbers(functools.reduce(self._drawn_on, (k for k, lines in enumerate(self.lines) if self.filled[k] and lines), self.whole))

    def _drawn_on(self, top: np.ndarray, k: int) -> np.ndarray:
        """Heights over the whole with the k-th shape's before them, where that is."""
        (own, z, low, high), (x, y) = self.own(k), self.grid.middles()
        return np.where(self.grid.inside(self.lines[k], self.evenodd[k]), own.seen(low + z * ((high - low) / 65535), x[None, :], y[:, None]), top)

    def limbs(self, order: tuple) -> list[list]:
        """For each shape the capsules that throw its shadow, over the drawing as it was lit and by the `order` in which it is painted:
        at both ends (x, y, how high it lies there, how high over that its middle is, radius). They lie on the forms of what was
        drawn before, at the highest within the shape's thickness: a neck goes over the collar, and not down to where the coat
        ends. None has what is as thin as a line, nor, unless it was named, what lies by itself on what was drawn before it: a
        cheek, a spot, a fold."""
        if (known := self.cast.get(order)) is not None:
            return known
        out, below = [[] for _ in self.lines], np.zeros((self.grid.rows, self.grid.cols), bool)
        ids, top = [of for of, _ in self.objects], self.whole.astype(np.float64)
        for k in order:
            lines, evenodd, filled, (of, named) = self.lines[k], self.evenodd[k], self.filled[k], self.objects[k]
            if filled and lines:
                inside = self.grid.inside(lines, evenodd)
                lies = ids.count(of) == 1 and (below & inside).sum() >= .97 * inside.sum()
                thick = _thickest(stands := _stands(*self.up(k)))
                if (named or named is None and not lies) and (thick >= F.NONE * self.whole.max() or named and not self.filled_by(k)):
                    floor = F.held(self.grid, top, thick)
                    out[k] = [[(a, b, F.DEPTH * max(float(self.grid.seen(floor, np.array(a), np.array(b))), 0), *up) for a, b, _, *up in way] for way in stands]
            if filled and lines:
                below |= inside
                top = self._drawn_on(top, k)
        self.cast[order] = out
        return out

    @functools.cached_property
    def casting(self) -> frozenset:
        """Which of its shapes throw its shadow as one, where it is one thing: none where others were named and it wasn't, nor of what is drawn on a head besides
        that, nor what lies under a thing that does. All of a limb. Of what has layers, a head, those that swell in them and weren't left out: not what
        lies behind it, nor its features."""
        if self.beside or not any(p.throws for p in self.placed) or not any(named is not False for _, named in self.objects):
            return frozenset()
        layered = any(p.layer is not None for p in self.placed)
        return frozenset(k for k, (p, (_, named)) in enumerate(zip(self.placed, self.objects)) if not layered or p.layer is not None and p.swells and named is not False)

    @functools.cached_property
    def thrown(self) -> list[tuple]:
        """The outlines of these."""
        return [(self.lines[k], self.evenodd[k]) for k in sorted(self.casting) if self.filled[k] and self.lines[k]]

    @functools.cached_property
    def filled_by_limb(self) -> bool:
        """The same of all of it as `filled_by`."""
        grid, inside = self.held
        return F.unlike(grid, inside, F.limbs(grid, inside)) <= F.UNLIKE

    @functools.cached_property
    def held(self) -> tuple:
        """Finer cells over all that it throws, and which of them that holds."""
        p = np.vstack([line for lines, _ in self.thrown for line in lines])
        grid = F.Grid((*p.min(0), *p.max(0)), 64, 3)
        return grid, functools.reduce(np.logical_or, (grid.inside(*outline) for outline in self.thrown))

    @functools.cached_property
    def limb(self) -> list:
        """The same capsules of all that it throws, which is one thing and lies on whatever it is moved before."""
        if not self.thrown:
            return []
        grid, inside = self.held
        return _stands(grid, inside, F.swelled(grid, inside, self.thrown))

    @functools.cached_property
    def base(self) -> frozenset:
        """The shapes that the others are laid on: a head's own drawing, neither its features nor what is laid before it, nor what lies behind."""
        return frozenset(k for k, p in enumerate(self.placed) if p.layer is not None and p.layer.own and p.swells and self.filled[k] and self.lines[k])

    def holds(self, them: frozenset, x: float, y: float) -> bool:
        """Whether some of its shapes cover a place."""
        if them not in self.covers:
            self.covers[them] = functools.reduce(np.logical_or, (self.grid.inside(self.lines[k], self.evenodd[k]) for k in them), np.zeros((self.grid.rows, self.grid.cols), bool))
        return bool(self.grid.seen(self.covers[them], np.float64(x), np.float64(y)) > .5)

    @functools.cached_property
    def sizes(self) -> list[float]:
        return [float(np.prod(np.ptp(np.vstack(lines), 0))) if lines else 0.0 for lines in self.lines]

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


def _numbers(z: np.ndarray) -> tuple[np.ndarray, float, float]:
    """Heights as whole numbers, from what the first of them is to what the last is."""
    low, high = float(z.min()), float(max(z.max(), z.min() + 1e-6))
    return np.rint((z - low) / (high - low) * 65535).astype(np.uint16), low, high


def _stands(grid: F.Grid, inside: np.ndarray, z: np.ndarray) -> list[list]:
    """The capsules that fill what is swelled so, each end as in `Body.limbs`, and as high as that swell."""
    high = lambda a, b, r: max(SHADOW_STANDS * float(grid.seen(z, np.array(a), np.array(b))) - r, SHADOW_LIES * r)  # noqa: E731
    return [[(a, b, 0.0, high(a, b, r), r) for a, b, r in way] for way in F.limbs(grid, inside)]


def _thickest(ways: list) -> float:
    return max((r for way in ways for *_, r in way), default=0.0)


def _holds(points: np.ndarray) -> bool:
    """Whether an outline holds anything: a level line doesn't, nor does a point."""
    return bool(np.ptp(points, 0).min() > 1e-9 * (1 + np.abs(points).max()))


def _evenodd(node) -> bool:
    return bool(getattr(node, "fill_rule", 0))


def _bodies(figures: list[Lying], number: Callable, objects: dict) -> list[Body]:
    """Shapes on figures, as the bodies they are (`rig.sheet`)."""
    out, by_body = [], {}
    sizes = {id(by): _size(by, number) for by in {id(on.by): on.by for on in figures}.values()}
    across = max((size * long for size, long in sizes.values()), default=1.0)
    for on in figures:
        place = (float(on.M[0, 0]), float(on.M[1, 0]), float(on.M[0, 1]), float(on.M[1, 1]), float(on.t[0]), float(on.t[1]))
        lines = [] if on.points is None else F.flattened(on.verbs, on.points)
        placed = Placed(on.path.node, place, lines, on.by._swells(on.path), on.throws, on.layer)
        by_body.setdefault(on.body, {}).setdefault(on.one, (on.by, [], on.turns))[1].append(placed)
    for thing, ones in by_body.items():
        for one, (by, placed, turns) in ones.items():  # a lid lies on the head that it is drawn for, and what is on no other drawing with each
            beside = [(p.lines, _evenodd(p.node)) for p in ones.get((), (by, [], ()))[1] if not _empty(p.node)] if one else []
            scale = sizes[id(by)][0]
            out.append(Body(placed, beside, by._relief, across / scale or None, scale, thing=thing, objects=objects, turns=turns))
    return out


def _size(by, number: Callable) -> tuple[float, float]:
    """How large a length of a figure is in the scene, and how large the figure is as it was drawn, all of it."""
    a, b, c, d, _, _ = begins_at(by.node, placed=False)
    ends = [end for m in by.get_family() if m.node is not None and _paint.takes_gradients(m.node) and (on := lying(m, number)) is not None
            and on.by is by and on.points is not None and len(on.points) for end in (on.points.min(0), on.points.max(0))]
    return max(abs(a * d - b * c) ** .5, 1e-9), float(np.ptp(ends, 0).max()) if ends else 0.0


@dataclass(eq=False)
class Lit:
    """How a node is lit, written on it as `lit`: as part `k` of `body`, its form the swell of that or `form`, its colours those that
    follow from its own or `palette`'s, `grain`, `brush` and `torn` those of its `stuff` with what was said of them. `place` took its
    own coordinates to the drawing's when it was lit, and `verbs` and `points` were its outline then, None for one that a figure
    bent, which nothing edits. `figure`: the same for all that was lit at once, and another for that of a copy; `others`: what else
    throws its shadow on it, its node and how it lies. What is there for its shadow alone has a body and a place. `sunk`: the hollow that
    it is or lies in, by which shape of the body that is, and how deep. `things`: what throws its shadow on it in a space (`ground.Thing`). `wide`: those of
    its lamps that are pictures or skies, which `lamps` hasn't, and `home` the room that a copy is of (`given.Home`). `named`: the shapes of each that `casts=`
    named, for those that stand in other layers of the world (`depth.py`); `stuffed`: whether its author said its stuff."""

    body: Body
    k: int
    place: tuple
    verbs: object
    points: object
    form: Form | None = None
    palette: Palette | None = None
    stuff: Stuff = Stuff()
    lamps: tuple = ()
    said: Light | None = None
    grain: float = 0.0
    brush: float = 0.0
    torn: float = 0.0
    figure: object = None
    others: tuple = ()
    sunk: tuple | None = None
    things: Sequence = ()
    wide: tuple = ()
    home: object = None
    named: tuple = ()
    stuffed: bool = False

    def under(self, memo: dict) -> Lit:
        """It on a copy that `memo` made: lit by the lamps copied with it, and by the same ones where they weren't."""
        from .given import Home

        lamps, wide = (tuple(memo.get(id(lamp), lamp) for lamp in some) for some in (self.lamps, self.wide))
        figure = memo.setdefault(("figure", id(self.figure)), object())
        made = memo["copied"] if "copied" in memo else memo.setdefault("copied", next(_COPIES))
        home = memo.setdefault(("home", id(self.home)), Home(self.home, made))
        return replace(self, lamps=lamps, wide=wide, home=home, form=self.form and self.form._under(memo), figure=figure,
                       others=tuple((memo.get(id(node), node), on) for node, on in self.others), things=[once(t, memo) for t in self.things],
                       named=tuple(tuple(memo.get(id(m), m) for m in some) for some in self.named))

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


_ANY = False  # whether anything was ever lit here
_COPIES = itertools.count()  # for each copy that takes light along
_PLACES = "translation", "rotation", "angle", "skew", "scale"


def _outline(node) -> tuple:
    return (None, None) if node.__dict__.get("bent") else (getattr(node, "verbs", None), getattr(node, "points", None))


def light_bodies(bodies: list[Body], said: dict, light: Light, grain: float, brush: float, torn: float, others: Sequence[Lit] = ()) -> None:
    """Lights the shapes of some bodies, by what is `said` of each node, its form, palette and stuff. Without a form said by hand
    those of a body are one swelled from all their outlines. It is only written down: a shape may be moved, scaled, turned or copied
    after."""
    global _ANY
    _ANY = True
    figure, others = object(), tuple((on.body.nodes[on.k], on) for on in others)
    lamps, wide = (tuple(lamp for lamp in light.lamps if lamp.wide is of) for of in (False, True))
    for lamp in wide:
        if lamp.picture is not None and lamp.node.shows.drawn is None:
            from .given import drawn_so

            lamp.node.shows.drawn = drawn_so(lamp.picture)
    for body in bodies:
        sunk = _sunk(body, [said[id(p.node)][0] for p in body.placed])
        for k, (node, place, *_) in enumerate(body.placed):
            form, palette, stuff = said[id(node)]
            node.lit = Lit(body, k, place, *_outline(node), form, palette, stuff, lamps, light, stuff.grain * grain, stuff.brush * brush, min(stuff.torn * torn, 1.0), figure, others, sunk.get(k), wide=wide)


def _sunk(body: Body, forms: list) -> dict:
    """Which shapes of a body are a hollow, by the form said of them, or lie in one: wholly, drawn after it, and with no form said."""
    out: dict = {}
    over = [0.0 if isinstance(z := node.base("z_index"), Expr) else float(z) for node in body.nodes]
    for k in sorted(range(len(forms)), key=over.__getitem__):  # as they are painted
        form = forms[k]
        if isinstance(form, Hollow):
            out[k] = k, form.depth
        elif form is None and out and body.filled[k] and body.lines[k]:
            for j in reversed([j for j in out if out[j][0] == j]):
                (grid, inside, _), over = body.up(k), body.up(j)[0]
                x, y = np.meshgrid(*grid.middles())
                if over.seen(body.up(j)[1].astype(float), x[inside], y[inside]).mean() >= .97:
                    out[k] = out[j]
                    break
    return out


def _swelled(swell: tuple, inner: tuple) -> FormNode:
    """A swell as one picture of heights, for a shape whose own coordinates `inner` takes the drawing's to."""
    grid, heights, low, high = swell
    size = F.DEPTH * abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
    piece = FormPiece("picture", (0, 0), heights=heights, size=grid.size, low=low * size, high=high * size,
                      place=_paint._through(inner, (1.0, 0.0, 0.0, 1.0, grid.x0, grid.y0)))
    return FormNode([piece], [(0.0, 0.0, 0.0, 0.0)])


def _light(lamp, name: str, border: tuple, lit: Lit, grain: float, share, turned: tuple = (0.0, 0.0)) -> FormLight:
    at, soft, gain, cut, cover = border
    if name == "light":
        at = _BORDERS["seam"][0] + lit.stuff.seam
    color = getattr(lit.palette, "other" if name == "rim" else name, None)
    if color is not None and name == "rim":  # a little brighter than the lamp's other light
        color = tuple(X.minimum(1.12 * v + .05, 1.0) if is_expr(v) else min(1.12 * v + .05, 1.0) for v in color[:3])
    stops = []
    for offset, alpha in _PROFILE:
        s = GradientStop()
        s.offset, s.opacity = offset, alpha * cover
        if color is not None:
            s.fill_color = color[:3]
        stops.append(s)
    out = FormLight(lamp._lamp, StopList(*stops), ends=_ENDS, cut=cut, grain=grain, rim=turned, on_base=F.ON_BASE[name] if color is None else None)
    out.at, out.softness, out.gain = at - lit.said.more.value, soft * lit.stuff.edge * lit.said.edge.value, gain if share is None else gain * share
    return out


def _made(node) -> None:
    """Gives a node the nodes of its light."""
    lit = node.lit
    (body, k), place = lit.body.part(lit.k), lit.now(node)
    inner = _paint._inverse(place)
    if lit.form is not None:
        form = lit.form._on(node, place, body, k)
    else:
        form = _swelled(body.own(k) if lit.sunk is None or body is not lit.body else body.sunk(k, *lit.sunk), inner)
    strokes = None
    node.add(form)
    if (lit.brush > 0 or lit.grain > 0) and body.drawn:
        node.add(drawn := ImagePaint(_BLANK))  # for the marks, once it is known how fine they are seen (`_brushed`)
        grid = body.grid
        strokes = PaintUse(drawn, _paint._through(inner, (grid.size[0], 0.0, 0.0, grid.size[1], grid.x0, grid.y0)), "user")
    (key, *others), share = lit.lamps or (None,), _share_of(node)
    torn = lit.torn if strokes is not None else 0.0
    grain = _GRAIN * (1 + _TEARS * torn) * lit.grain if strokes is not None else 0.0
    node.add(paint := FormPaint(form, *(_light(lamp, "other", _OTHER, lit, grain, share) for lamp in others),
                                *(_light(key, name, border, lit, grain, share) for name, border in _BORDERS.items() if key is not None),
                                *(_light(lamp, "rim", _RIM, lit, grain, share, _TURNED) for lamp in others if lamp.far and not (lit.form and lit.form._lies)),
                                strokes=strokes, share=_SHARE, torn=torn))
    paint.turned = {}  # by the lamps' ids, the ones that stand for them (`_turn_lamps`)
    paint.by, paint.marks, paint.laid, paint.comes = lit, (body, inner), (), ()  # in a space: the sheets of what throws its shadow on it, and what stands before its lamps


def _brushed(paint) -> None:
    """Gives a paint its brush marks, as fine as its body is seen in the film."""
    if paint.strokes is not None:
        body, inner = paint.marks
        paint.strokes.node.pixels, reach = body.strokes(inner, paint.by.stuff.hairs)
        paint.reach = _MARKS * max(paint.by.brush, 1e-4) * reach


def _unmade(node) -> None:
    paints = [c for c in node.children if isinstance(c, FormPaint)]
    gone = {id(n) for p in paints for n in (p, p.form, p.strokes and p.strokes.node, *(f for sheet in p.laid for f in sheet.forms.values()))}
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


def stand(compiler) -> None:
    """Once every clip is written (`mobject/world.py` too): the lamps as they light the scene's solids, where those of drawings are in the world, and the
    light that what is drawn gives, for which it has to be known what is ever seen."""
    depth.burn(compiler)
    _lamp.stand(compiler)
    if not _ANY:
        return
    core = compiler.core
    nodes = [n for n in _under(core.root) if n.__dict__.get("lit") is not None]
    if not any(n.lit.wide or isinstance(n.lit.form, OnSurface) or "light_gives" in n.__dict__ for n in nodes):
        return
    from . import given

    floors, at, shown = compiler.__dict__.get("_spaces", ([], {}, {}))
    late = [n for n in nodes if "light_known" not in n.__dict__]  # it came with the compile
    for node in nodes:  # what a change as one shape draws in the place of a surface: the sheets of its light lie under that one, which may be on no scene
        if "light_of" in node.__dict__ and isinstance(node.lit.form, OnSurface) and _paint_of(node) is not None:
            _unmade(node)
            for c in [c for c in node.children if isinstance(c, FormNode)]:
                node.children.remove(c)
                c.parent = None
            late.append(node)
    if late:
        for node in late:
            _made(node)
            node.light_known = True
        more = _in_spaces(core, late, core.root, known=floors)
        floors, at, shown = floors + more[0], at | more[1], shown | more[2]
    after: dict = {}
    for n, source in compiler.shapes.in_place() if "shapes" in compiler.__dict__ else ():
        after.setdefault(id(source), []).append(n)
    order = _painted(core.root)
    nodes.sort(key=lambda n: order[id(n)])
    there = {id(n) for n in nodes}
    given.stand(compiler, nodes, sorted((f for f in floors if id(f.node) in there and "light_of" not in f.node.__dict__), key=lambda f: order[id(f.node)]), at, shown, after)


def _look(nodes: list, scene) -> float:
    """Tells each body of what is lit how fine a frame shows it where it is seen the largest, as the script knows it: as the film begins
    or as its plays leave it, from the nearest that the camera was at the end of one (then `finer`). Returns how near that is."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.rig.reads import as_it_begins, as_left
    from palladion.timeline.script_state import _ValueUnknown
    from palladion.timeline.view import frame_height, frame_of

    state, high = scene._script, frame_height(scene)
    begins = frame_of(scene)[1]
    if is_expr(begins):  # it follows a value, of which the first is known
        from palladion.core.lighting import _Unknown
        from palladion.three_d.camera import _at_start

        try:
            begins = _at_start(begins)
        except _Unknown:
            begins = high
    near = min(v for v in (begins, state and state.nearest) if v)
    fine, size = _LINES / min(map(float, scene.core.frame_size)) * high / near, {}
    for node in nodes:
        body = node.lit.body.part(node.lit.k)[0]
        seen = [(node, as_it_begins)]
        if state is not None:
            seen.append((state.memo.get(id(node), node), lambda v: as_left(v, state)))
        for one, number in seen:
            try:
                size[body] = max(size.get(body, body.scale), _length(one, node.lit, number))
            except (NotImplementedError, ValueError, SceneInvalid, DiagnosticError, _ValueUnknown):  # not known, or another drawing by then
                size.setdefault(body, body.scale)
    for body, long in size.items():
        body.fine = fine * long
    return high / near


def finer(compiler) -> None:
    """Has the marks finer on what the film shows larger at some moment than `_look` knew, now that every clip is written: on what grows
    and shrinks again, on what is as large, or seen from as near, as a value says."""
    nodes, near = compiler.__dict__.get("_lit", ((), 1.0))
    if not nodes:
        return
    from .largest import largest

    lines, things = _LINES / min(map(float, compiler.core.frame_size)), []
    nodes = {id(n): n for n in (*nodes, *_under(compiler.core.root)) if n.__dict__.get("lit") is not None}.values()
    for node in nodes:
        body = node.lit.body.part(node.lit.k)[0]
        try:
            a, b, c, d = node.lit.now(node)[:4]
        except SceneInvalid:  # another drawing by now
            continue
        things.append((node, abs(a * d - b * c) ** -.5, body.fine / lines / near, body))
    most: dict = {}
    for (*_, body), size in zip(things, largest(compiler, [t[:3] for t in things], near) or ()):
        most[body] = max(most.get(body, 0.0), lines * size)
    for body, fine in most.items():
        if fine > (1 + 1e-6) * body.fine:  # by more than numbers are rounded
            body.fine = fine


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
    _lamp.place(core, compiler)
    if not _ANY:
        return
    from palladion.mobject.membership import reachable

    lit = [n for n in _under(core.root, *compiler.outside()) if n.__dict__.get("lit") is not None]
    if not lit:
        return
    depth.lie(lit, compiler)
    compiler.__dict__["_lit"] = lit, _look(lit, compiler.s)
    for node in lit:
        _made(node)
        node.light_known = True
    comes = {id(h.node) for h in reachable([h for item in compiler.items for h in _brought(item) if h is not None]) if h.node is not None}
    lamps = list({id(lamp): lamp for n in lit for lamp in (*n.lit.lamps, *n.lit.wide)}.values())
    for lamp in lamps:
        if lamp.node.parent is None and id(lamp.node) not in comes:  # what holds one is not shown for it (`settle`)
            core.root.add(lamp.node)
            compiler.__dict__.setdefault("_for_drawings", set()).add(id(lamp.node))
            compiler.__dict__.setdefault("_lamps_there", []).append(lamp)  # it may stand in the world
            lamp._upright = 1  # also in a scene of solids
            if lamp._kind == "near":  # one that burns where something on a card in the world is, for the drawings there: by its place on that
                where = lamp.node.base("translation")
                if any(a is not b for a, b in zip(where, sheeted(where))):
                    lamp.node.translation = sheeted(where)
        lamp.begins()
        for screen in lamp._screens:
            if screen.node.parent is None:
                core.root.add(screen.node)
    if any(lamp.wide for lamp in lamps):
        from . import given

        given.unseen(core, comes, lamps)
    compiler._spaces = _in_spaces(core, lit, core.root, *compiler.outside())
    core.enroll(*compiler.outside())  # what the lamps and what stands on a ground follow


def lamps_by(handles) -> list:
    """The lamps by which some of these are lit, each once: they needn't be on the scene, and may stand in the world."""
    lit = (h.node.__dict__.get("lit") for h in handles if h.node is not None) if _ANY else ()
    return list({id(lamp): lamp for one in lit if one is not None for lamp in (*one.lamps, *one.wide)}.values())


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


def settle(core, nets: dict, compiler) -> None:
    """Has the light on each shape take the place of the shape's colour. `nets` keeps those that it lies on (`rig.sheet.at_rest`)."""
    if not _ANY:
        return
    nodes, kept, bare, shone, late, turned = _under(core.root), [], {}, set(), [], {}
    lit = {id(n) for n in nodes if n.__dict__.get("lit") is not None}
    for node in nodes:
        if id(node) not in lit:
            continue
        if node.fill_paint is not None and node.lit.palette is not None:
            kept.append(_paint._named(node))
            _unmade(node)
            continue
        if _empty(node):
            bare.setdefault(id(node.lit.said), node)
            _unmade(node)
            continue
        shone.add(id(node.lit.said))
        paint = _paint_of(node)
        if paint is None and "light_known" in vars(node):  # it isn't seen in the one frame that is written, and is there for its place
            continue
        if paint is None:  # it came with the compile
            _made(node)
            late.append(node)
            paint = node.children[-1]
        _brushed(paint)
        paint.casters = ()
        for lamp in (*paint.by.lamps, *paint.by.wide):
            top = _top(lamp.node)
            if top is not core.root:
                core.root.add(top)
                if top is not lamp.node:  # what holds it was not put on the scene
                    top.visible = 0.0
            if lamp.wide:
                continue
            if lamp._kind == "near" and lamp.over is None and (middle := _middle(lamp)) is not None:
                lamp._lamp.translation = (*middle, depth.front(lamp))
            lamp._lamp.fill_color = _now(lamp.node)
        _turn_lamps(core, node, paint, turned)
        node.rest = at_rest(core, node, nets)
        _on(node, paint)
        node.fill_paint = PaintUse(paint, unit="user" if node.rest is None else "rest")
    _in_spaces(core, late, core.root)
    nodes = [n for n in nodes if id(n) in lit and n.fill_paint is not None and isinstance(n.fill_paint.node, FormPaint)]
    _cast(core, nodes)
    _stand(core, nodes)
    depth.settle(core, nodes, compiler)
    _let_through(core, nodes)
    _of_turned(nodes)
    _share(nodes)
    if bare := [_paint._named(n) for said, n in bare.items() if said not in shone]:
        warnings.warn(f"set_light: {', '.join(sorted(bare))} never has a fill, and light is on what is filled: give it `fill_opacity=1`",
                      stacklevel=2)
    if kept:
        warnings.warn(f"set_light: {', '.join(sorted(set(kept)))} keep their gradient or picture and are not lit, for the palette has "
                      "all colours of the light: leave `palette=` out, and the lamps shine on what is there", stacklevel=2)


def _paint_of(node) -> FormPaint | None:
    """The paint of a node's light, before it takes the place of the node's colour."""
    return next((c for c in node.children if isinstance(c, FormPaint)), None)


def _middle(lamp) -> tuple | None:
    """Where a lamp is drawn, in its own coordinates; None where that follows a value."""
    if not isinstance(lamp.node, Path) or isinstance(lamp.node.points, tuple):
        return None
    p = np.asarray(lamp.node.points).reshape(-1, 2)
    return tuple(map(float, (p.min(0) + p.max(0)) / 2))


def _turn_lamps(core, node, paint: FormPaint, made: dict) -> None:
    """A form says how a drawing lies as it was drawn. On what a figure turns out of that plane, a head, the lamps come from where they are for it as it is
    turned (`Posed._lamp`): the light stays where it is and the head goes round in it, whichever of its drawings shows. Such a lamp lies under the figure and
    stands for the one that is there."""
    bent = node.__dict__.get("bent")
    by = None if bent is None else bent.by()
    if by is None or (turns := by._lamp(bent.how)) is None:
        return
    for light in (c for c in paint.children if isinstance(c, FormLight)):
        lamp = light.lamp
        if (key := (id(by), id(lamp), by._side_of(bent.how))) not in made:
            place, unit = _lamp_in(lamp, by.node, made)
            by.node.add(own := FormLamp(far=lamp.far))
            (own.translation, farther), own.gain, own.fill_color = turns(place, lamp.far), lamp.read("gain"), lamp.fill_color
            if not lamp.far:
                reach = lamp.read("reach")
                own.reach = reach * unit * farther
                own.gain = own.gain * X.where((reach > 0) & (unit <= 0), 0.0, 1.0)  # grown from nothing it reaches nowhere, and a reach of 0 is everywhere
            bring(core.root, by.node, own)
            made[key] = own
        light.lamp = made[key]
        paint.turned[id(lamp)] = made[key]


def _of_turned(nodes: list) -> None:
    """What takes one lamp from a paint takes the one that stands for it there (`_turn_lamps`)."""
    made: dict = {}
    for paint in (n.fill_paint.node for n in nodes):
        casters = []
        for c in paint.casters:
            if (own := paint.turned.get(id(c.lamp))) is not None:
                c = made.setdefault((id(c), id(own)), (c, replace(c, lamp=own)))[1]
            casters.append(c)
        paint.casters = tuple(casters)


def _lamp_in(lamp: FormLamp, node, made: dict) -> tuple[tuple, object]:
    """Where a lamp is in a node's space, or its direction there, turned and as long as it was; and what a length of the lamp's own space is in that. It is what
    the engine finds for a lamp and what it shines on (`SceneEvaluator::lamp_in`), whatever they lie under and if they are in layers of the scene that stand apart."""
    if (key := ("beside", id(lamp))) not in made:
        # A lamp has no place that can be read, so one stands beside it; and where nothing of its own is, and a unit from there to both sides.
        made[key] = at, zero, right, up = Group(), Group(), Group(), Group()
        lamp.parent.add(*made[key])
        at.translation, right.translation, up.translation = tuple(lamp.read("translation", k) for k in range(3)), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)
    at, zero, right, up = ([p.read_place(k, node) for k in range(3)] for p in made[key])
    # As large as the unit's square is of the node's, whichever way the two are turned; a node that is stretched is so in what it reads across.
    a, b, c, d = (node.read_world(i) for i in (0, 1, 4, 5))
    size = X.sqrt(abs(a * d - b * c))
    (ux, uy, uz), (vx, vy, vz) = (((a * x + c * y) / size, (b * x + d * y) / size, z) for x, y, z in ([v - o for v, o in zip(to, zero)] for to in (right, up)))
    square = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
    unit = X.sqrt(X.sqrt(sum(v * v for v in square)))
    return (tuple((v - o) / unit for v, o in zip(at, zero)) if lamp.far else tuple(at)), unit


def _share(nodes: list) -> None:
    """Has the paints of what is lit name one form, one ground, one picture of brush marks and for their lights one list of stops where
    theirs say the same, as most do: by themselves they would be nearly all of a package, and be looked at at every frame."""
    there: dict = {}

    def one(n):
        if n is None or (key := _same(n)) is None:
            return n
        top = _keeper(n)
        first = there.setdefault((id(top), key), n)
        if first is not n:
            for m in (n, *([first] if first.parent is not top else [])):
                m.parent.children.remove(m)
                m.parent = None
            if first.parent is None:
                top.add(first)
        return first

    for paint in {id(n.fill_paint.node): n.fill_paint.node for n in nodes}.values():
        paint.form, paint.ground = one(paint.form), one(paint.ground)
        if paint.strokes is not None:
            paint.strokes = replace(paint.strokes, node=one(paint.strokes.node))
        for light in (c for c in paint.children if isinstance(c, FormLight)):
            light.stops = one(light.stop_list())


def _same(n) -> tuple | None:
    """What a form, a picture of marks or a list of stops says; None where clips are on it."""
    if any(m.clips() for m in (n, *n.children)):
        return None
    said = lambda v: tuple(map(said, v)) if isinstance(v, tuple) else id(v) if is_expr(v := fold(v)) else v  # noqa: E731
    more = ()
    if isinstance(n, FormNode):
        more = said(n.components), tuple((q.shape, q.ends, q.flat, id(q.heights), q.size, q.place, q.low, q.high) for q in n.pieces)
    elif isinstance(n, ImagePaint):
        more = id(n.pixels), n.pixelated, n.tinted, n.wrap
    return n.KIND, tuple(sorted((name, said(v)) for name, v in n.stated_properties().items())), more, tuple(_same(c) for c in n.children)


def _painted(root) -> dict:
    """Which of the nodes under it is painted when, the first of all 0, by where they begin: in the renderer's order (`cpp/eval/include/palladion/eval/paint_order.h`). One that lies
    beside another (`Node.order_by`), a cup in a hand, has its place there, whenever it does, and those on one side of it are among themselves as siblings are."""
    still = lambda v: 0 if isinstance(v, Expr) else float(v)  # noqa: E731
    in_order = lambda nodes: sorted(nodes, key=lambda n: tuple(still(n.base(k)) for k in ("z_index", "paint_rank")))  # noqa: E731
    beside: dict = {}  # a host's id -> the nodes that lie right behind it, and right before it
    apart, stack = {}, [root]
    while stack:
        node = stack.pop()
        stack.extend(reversed(node.children))
        if node.order_by and (at := _beside(node)) is not None:
            beside.setdefault(id(at[0]), ([], []))[not at[1]].append(node)
            apart[id(node)] = node
    out, stack = {}, [*((n, False) for n in apart.values()), (root, False)]  # those too, last, whose host is not there
    while stack:
        node, itself = stack.pop()
        if id(node) in out:
            continue
        behind, over = map(in_order, beside.get(id(node), ((), ())))
        if behind and not itself:
            stack += [(node, True), *((n, False) for n in reversed(behind))]
            continue
        out[id(node)] = len(out)
        stack += [(n, False) for n in reversed([*(c for c in in_order(node.children) if id(c) not in apart), *over])]
    return out


def _beside(node) -> tuple | None:
    """What a node lies beside, and whether behind that, of all that it may (`Node.order_by`); None where that is its own place."""
    if (said := vars(node).get("_lies_by")) is not None:
        return said
    k = node.base("paint_order")
    if isinstance(k, Expr) or not k and not node.clips("paint_order"):
        return None
    return node.order_by[int(k) - 1] if k else node.order_by[-1]


def _cast(core, nodes: list) -> None:
    """Has the parts of each lit drawing take the lamps from those drawn before them."""
    drawings: dict = {}
    for node in nodes:
        on = node.lit
        if on.said.shades() and on.body.filled[on.k] and any(not lamp.far for lamp in on.lamps):
            drawings.setdefault(id(on.figure), []).append((node, on))
    painted, same, made = _painted(core.root) if drawings else {}, {}, {}

    def of_one(body: Body) -> Body:
        """The first there was of the bodies that are the same shapes: what stands before several drawings is had once. How large one is in the scene
        is of when it was lit, and is asked of its own."""
        return body if body.thing is None else same.setdefault((body.thing, body.casting, tuple((id(p.node), p.place) for p in body.placed)), body)

    for parts in drawings.values():
        if any(node.clips("z_index") or isinstance(node.base("z_index"), Expr) for node, _ in parts):
            warnings.warn("set_light: a part of a lit drawing comes to lie over or under another later on (z_index), and their shadows "
                          "on one another go by how they lie at first: leave them out, `shadow=0`, or light that part by itself", stacklevel=2)
        lit = {id(node) for node, _ in parts}
        every = [*parts, *(o for o in parts[0][1].others if id(o[0]) in painted and id(o[0]) not in lit)]
        every.sort(key=lambda p: painted[id(p[0])])
        stands: dict = {}  # for what throws as one, the largest shape there is of that, and how large it is in the scene as all others are here
        heads: dict = {}  # and what is laid on one another on a thing
        order: dict = {}
        for node, on in every:
            order.setdefault(id(on.body), []).append(on.k)
            if (body := of_one(on.body)).thing is not None and on.k in body.casting and body.sizes[on.k] > stands.get(body, (-1, None))[0]:
                stands[body] = body.sizes[on.k], node, on.body.scale
            if on.body.placed[on.k].layer is not None:
                heads.setdefault(on.body.thing, _Head(node.__dict__["bent"].by(), parts[0][1])).met(node, on)
        least = F.NONE * max((_thickest(body.limb) * scale for body, (_, _, scale) in stands.items()), default=0)
        thrown: list[_Thrown] = []  # by what has been met so far, from the front
        layers: dict = {}  # and of what is laid in layers on one thing: how high each lies
        for node, on in reversed(every):
            body, k, inner = of_one(on.body), on.k, _paint._inverse(on.now(node))
            of, size, (goes, m) = body.thing or (id(body), body.objects[k][0]), _size_of(inner), _goes_with(node)
            m = _paint._through(m, inner)  # from the drawing as it was lit
            box = _box(body.lines[k], m)
            others = [t for t in thrown if t.of != of and not _in_turn(t.turns, body.turns)] if id(node) in lit and not (on.form and on.form._lies) else []
            if on.named and others:  # those of other layers are another's (`depth.py`)
                mine = depth._layer(node)
                others = [t for t in others if t.layer is mine or t.layer is None or mine is None]
            most = SHADOW_REACH * max((t.thick for t in others), default=0)
            others = [t for t in others if t.goes is not goes or _near(box, t.box, (most / t.thick + 1) * t.beside)]
            layer, over = on.body.placed[on.k].layer, {}
            if layer is not None:
                over = {name: high - layer.high for name, high in layers.get(of, {}).items() if name != layer.name and high > layer.high} if id(node) in lit else {}
                if layer.high > 0 and on.k in on.body.casting:
                    layers.setdefault(of, {})[layer.name] = layer.high
            flats = [flat for name, high in over.items() if (flat := _flat(heads[of], name, LAYER_LIES * high, made))]
            ridges = _ridges(core, heads[of], made) if layer is not None and not layer.high and id(node) in lit else ()
            if others or flats or ridges:
                paint = node.fill_paint.node
                far = [(SHADOW_REACH * t.thick / on.body.scale, t.sheet) for t in others]
                round_ = [v for v, sheet in far if not sheet] + [c.reach for c in ridges]
                reach = max([v for v, _ in far] + [c.reach for c in ridges] + [LAYER_REACH * c.height for c in flats]) * size
                paint.casters = (*(t.caster(lies=not isinstance(on.form, Flat) and (body.thing is not None or t.of[0] != id(body))) for t in others), *flats, *(c.caster for c in ridges))
                paint.shadow = reach, reach * SHADOW_SOFT, min(round_, default=0) * size * SHADOW_LIFT, SHADOW_SPREAD
                if on.form is None and any(c.lies and c.picture is None for c in paint.casters):
                    node.add(ground := _swelled(body.ground, inner))
                    paint.ground = ground
                if _top(on.said.shadow.node) is not core.root:  # nothing read it before
                    core.root.add(on.said.shadow.node)
                for light in (c for c in paint.children if isinstance(c, FormLight) and not c.lamp.far):
                    light.shadowed = on.said.shadow.value
            ways = [] if not body.drawn or on.form is not None and not on.form._throws else body.limbs(tuple(order[id(body)]))[k] if body.thing is None else body.limb if body in stands and stands[body][1] is node else []
            thick = _thickest(ways) * on.body.scale
            apart = body.thing is None or body.thing == "whole"  # no figure, whose capsules bend with it
            sheet = apart and bool(ways) and not (body.filled_by(k) if body.thing is None else body.filled_by_limb)
            if sheet or thick > (0 if body.thing is None else least):
                all_of = body.lines[k] if body.thing is None else [line for lines, _ in body.thrown for line in lines]
                throws, wide = functools.partial(_caster, core, node, on, ways, made.setdefault((id(body), id(node)), {})), _thickest(ways)
                if sheet:
                    high = SHEET_LIES * float(max(np.ptp(np.vstack(all_of), 0)))
                    shapes = [node] if body.thing is None else [body.nodes[i] for i in sorted(body.casting) if body.filled[i]]
                    throws, wide = functools.partial(_sheet, shapes, high * size, throws, made.setdefault((id(body), id(node), "sheet"), {})), high * LAYER_REACH / SHADOW_REACH
                elif of in heads and (flat := _flat(heads[of], None, heads[of].by._overhang(), made)) is not None:
                    throws = lambda lies, flat=flat: flat  # noqa: E731
                thrown.append(_Thrown(of, throws, wide * on.body.scale, goes, _box(all_of, m), wide * _size_of(m), body.turns, sheet, depth._layer(node)))


#: How wide a straight edge is that is as soft as a Gaussian of width 1.
_RAMP = 12 ** .5


def _in_spaces(core, nodes: list, *tops, known: Sequence = ()) -> tuple[list, dict, dict]:
    """Has what is lit in the space of a ground lie, stand and hang there, before the scene is compiled: what follows of it a value reads that, and the
    one frame that is written keeps what it needs. `tops`: what holds the nodes, in the order in which it comes to be painted; `known`: surfaces that were
    laid before. Gives those that are surfaces, by
    their ids the sheets that others stand in, and by the lamps' those that a picture that shines stands in, as each surface sees it."""
    from palladion.rig.reads import beginning

    by_lamp: dict = {}
    for node in nodes:
        for lamp in node.lit.lamps:
            by_lamp.setdefault(id(lamp), (lamp, []))[1].append(node)
    laid = {id(node) for node in nodes if isinstance(node.lit.form, OnSurface)}
    hung = [some for some in by_lamp.values() if not some[0].far and some[0].over is not None or any(isinstance(s.away, Surface) for s in some[0]._screens)]
    shine: dict = {}
    pictures = {id(lamp): lamp for node in nodes for lamp in node.lit.wide if lamp._kind == "picture"}
    for key, lamp in pictures.items():
        # One stand_on call gives the whole drawing one sheet. Even on the
        # same ground, separately placed feet can give two different depths.
        places = {id(s): s for m in lamp.picture.get_family() if m.node is not None and (s := m.node.__dict__.get("stood")) is not None}
        if len(places) > 1:
            raise SceneInvalid("P.Lamp(picture=...) shines from one plane: use stand_on once on the whole picture, "
                               "or a separate lamp for each place it stands", lamp.node.site)
        if places:
            shine[key] = lamp, next(iter(places.values()))
    if not laid and not hung and not shine and not any(node.__dict__.get("stood") is not None for node in nodes):
        return [], {}, {}
    order: dict = {}
    for top in tops:
        order |= {k: len(order) + v for k, v in _painted(top).items()}
    nodes = sorted(nodes, key=lambda n: order.get(id(n), len(order)))
    with beginning() as number:
        floors = [Floor(node, node.lit.form.space) for node in nodes if id(node) in laid]
        standing: dict = {}

        def stands(thing: Thing) -> Standing:
            key = tuple(map(id, thing.shapes))
            if key not in standing:
                standing[key] = Standing(thing, number)
            return standing[key]

        sheets: dict = {}  # of each node that throws a shadow, where it stands
        for floor in floors:
            lit, paint = floor.node.lit, _paint_of(floor.node)
            for thing in lit.things:
                sheet = Sheet(floor, stands(thing), floors)
                sheet.write(lit.lamps, lit.said.shadow.value)
                paint.laid += (sheet,)
                for n in sheet.thing.nodes:
                    sheets.setdefault(id(n), []).append(sheet)
            for light in (c for c in paint.children if isinstance(c, FormLight)) if lit.things else ():
                light.shadowed = lit.said.shadow.value
        at, floor_of = {}, {id(floor.node): floor for floor in floors}
        for node in nodes:
            if id(node) not in laid and (sheet := _stands_in(node, sheets, [*known, *floors], stands)) is not None:
                at[id(node)] = sheet
                _paint_of(node).stands = sheet.stood(core.root)
        for lamp, some in by_lamp.values():
            if not lamp.far and lamp.over is not None or lamp._screens:
                _shine(core, lamp, some, {id(n): floor_of[id(n)] for n in some if id(n) in floor_of}, at, number)
        shown: dict = {}
        for lamp, said in shine.values():  # in each room that it lights, as that sees it
            thing, space = stands(Thing(said.drawing, np.array(said.began).reshape(-1, 2) if said.began else np.zeros((1, 2)))), said.on.ground.space()
            some = [f for f in floors if alike(f.space, space) and any(x is lamp for x in f.node.lit.wide)] or [Floor(None, space)]
            shown[id(lamp)] = [Sheet(f, thing, floors) for f in some]
        return floors, at, shown


def _stands_in(node, sheets: dict, floors: list, stands: Callable) -> Sheet | None:
    """The sheet in which what is lit stands, for the light on itself: the one of the shadow it throws, or where it was said to (`stand_on`)."""
    said = node.__dict__.get("stood")
    elsewhere = lambda f: said is not None and f.surface.ground is not said.on.ground  # noqa: E731
    if some := sheets.get(id(node)):
        return min(some, key=lambda sheet: (elsewhere(sheet.floor), not sheet.floor.surface.is_level))
    if said is None:
        return None
    if (key := ("said", id(said))) not in sheets:
        space, lies = said.on.ground.space(), maps_of(node)[2]
        # A copy of a room and of who stands in it have gone the same way since they were lit.
        floor = min((f for f in floors if alike(f.space, space)),
                    key=lambda f: (elsewhere(f), f.node.lit.home is not node.lit.home, round(float(np.abs(np.subtract(f.goes, lies)).max()), 6), not f.surface.is_level),
                    default=Floor(None, space))
        sheets[key] = Sheet(floor, stands(Thing(said.drawing, np.array(said.began) if said.began else _some(node))), floors)
    return sheets[key]


def _shine(core, lamp, nodes: list, floors: dict, at: dict, number: Callable) -> None:
    """Hangs a lamp over its place of the ground, and has what stands before it take its light from the `nodes` that it lights in a space, by what lies there. `floors`: those
    of them that do, and `at`: the sheets in which some others stand, by the nodes' ids."""
    middle, where, over = _middle(lamp) or (0.0, 0.0), None, None
    if not lamp.far and lamp.over is not None:
        core.enroll(_top(lamp.node))
        where = hang(lamp, list(floors.values()), middle, number)
        over = lamp.over if where is not None else None
    for screen in lamp._screens:
        away = screen.away if isinstance(screen.away, Surface) else None
        by = away or over
        if not floors and by is None:
            continue
        if where is None:
            m = begins_at(lamp.node, "lamp that shines through something", "put it where it is as the film begins, and have it move from there")
            x, y, z = (number(v) for v in (lamp._lamp.base("translation") if lamp.far else (*middle, lamp.front.value)))  # as the engine has a lamp stand in what holds it
            where = *(applied((*m[:4], 0.0, 0.0), x, y) if lamp.far else applied(m, x, y)), z * _size_of(m)
        rooms: dict = {}  # what one eye sees
        for floor in floors.values():
            rooms.setdefault(tuple(np.round((floor.eye.x, floor.eye.y, floor.eye.k), 6)), []).append(floor)
        rooms = [some for some in rooms.values() if away is None or alike(some[0].space, away.ground.space())] or [[Floor(None, by.ground.space())]]
        points = on_sheet(screen.get_all_points(), next((m.node for m in screen.get_family() if m.node is not None), None), number)
        if len(points) > 1 and not np.ptp(points, 0).any():
            raise SceneInvalid(f"what a lamp shines {screen.word} is as small as a point as the film begins, and where it stands goes by how it is drawn then: "
                               "have it grow from a little more than nothing, .01 of its size", lamp.node.site)
        soft, (began, grows) = lamp.soft.value * _thick(points, screen) / 2, grown(screen)
        plain, made = screen.word == "behind" or _plain(screen), {}
        in_room = {id(f.node): k for k, some in enumerate(rooms) for f in some}
        in_room |= {id(n): in_room.get(id(at[id(n)].floor.node), 0) for n in nodes if id(n) in at}
        for k, room in enumerate(rooms):
            those, eye = [n for n in nodes if in_room.get(id(n), 0) == k], room[0].eye
            figures: dict = {}
            for n in those:
                figures.setdefault(id(n.lit.figure), []).append(n.lit)
            highs = {figure: _high(some) for figure, some in figures.items()}
            lights = [lit_places(floors[id(n)], _some(n)) if id(n) in floors else _as_it_lies(n, highs[id(n.lit.figure)], at.get(id(n)), eye, number) for n in those]
            write, of = shone(core.root, lamp, where, screen, away and room[0].began(away.plane), eye, points, soft * began, soft * grows, lights, plain, made)
            forms = {id(n): write(n, floors[id(n)].begins) for n in those if id(n) in floors}
            shared = [forms[id(n)] for n in those if id(n) in forms and _top(n) is core.root] or [write(core.root, STILL)]  # what isn't of the room doesn't take it along
            for n in those:
                paint = _paint_of(n)
                paint.comes = paint.casters = (*paint.comes, FormCaster(stands=forms.get(id(n), shared[0]), **of))
                if id(n) not in forms and len(shared) > 1:
                    paint.__dict__.setdefault("shared", {})[id(shared[0])] = shared


def _some(node) -> np.ndarray:
    """Some places of a lit shape's outline, as it was lit."""
    lines = node.lit.body.lines[node.lit.k]
    p = np.vstack(lines) if lines else np.zeros((1, 2))
    return p[np.unique(np.linspace(0, len(p) - 1, 33).astype(int))]


def _as_it_lies(node, high: float, sheet: Sheet | None, eye, number: Callable) -> Lights:
    """What a lamp lights that is no floor, as the film begins: as `high` as its middle is over the picture, or over the sheet it stands in."""
    goes = maps_of(node)[2]
    z = number(node.lit.form.height) if isinstance(node.lit.form, Flat) else high
    p, z = np.stack(applied(goes, *_some(node).T), 1), z * _size_of(goes)
    if sheet is not None:
        z += sheet.began * _size_of(sheet.floor.goes)
        p = np.array([eye.at(*map(float, q), z)[:2] for q in p])
    return Lights(np.column_stack([p, np.full(len(p), z)]))


def _high(some: list) -> float:
    """How high over the page the middle is of what was lit at once."""
    return max((F.DEPTH * float(lit.body.whole.max()) * lit.body.scale / 2 for lit in {id(lit.body): lit for lit in some if lit.form is None and lit.body.drawn}.values()), default=0.0)


def _seen(root) -> set:
    """The nodes under it that are ever seen, by their ids: what was never brought on, or isn't there in the one frame that is written, is off for good."""
    out, stack = set(), [root]
    while stack:
        n = stack.pop()
        off = n.base("visible")
        if isinstance(off, Expr) or float(off) != 0 or n.clips("visible"):
            out.add(id(n))
            stack.extend(n.children)
    return out


def _stand(core, nodes: list) -> None:
    """Has what stands on a ground take the lamps from what lies in that space."""
    shadows: dict = {}
    there = _seen(core.root) if any(node.fill_paint.node.laid for node in nodes) else set()
    for node in nodes:
        paint = node.fill_paint.node
        for n in (n for sheet in paint.laid for n in sheet.thing.nodes) if isinstance(node.lit.form, OnSurface) else ():
            if (at := depth._layer(n)) is not depth._layer(node):  # in one picture at one distance a room keeps its painter's space
                raise SceneInvalid(f"{_paint._named(node)} is lit on a ground as it is painted, by its painter's eye, and {_paint._named(n)} {'has a distance' if at else 'is flat'}, "
                                   "seen by the camera's: light doesn't go between the two. Draw both in one group and give that the distance, or give the painted floor its own place, "
                                   "`floor.at_distance(below=1.6)`, without form=", node.site)
        for lamp in node.lit.lamps if isinstance(node.lit.form, OnSurface) else ():
            if (at := depth.burns_in(lamp)) is not None and at is not depth._layer(node):
                raise SceneInvalid(f"{_paint._named(node)} is lit on a ground as it is painted, by its painter's eye, and its lamp burns in another layer, seen by the camera's: light "
                                   "doesn't go between the two. Draw what the lamp burns at in one group with the room, or give the painted floor its own place, "
                                   "`floor.at_distance(below=1.6)`, without form=", node.site)
    for node in nodes:
        lit, paint = node.lit, node.fill_paint.node
        if not paint.laid:
            continue
        casters: list = []
        for sheet in paint.laid if lit.said.shades() and lit.lamps else ():
            if (key := sheet.thing.key) not in shadows:
                shadows[key] = Shadow(core.root, sheet.thing, there, functools.partial(pictured, _outlined), functools.partial(_limbs, core))
            casters += shadows[key].on(sheet, lit.lamps, lambda lamp: lamp.spreads_most(_begun))
        paint.casters, used = tuple(casters), {id(c.stands) for c in casters}
        for form in (form for sheet in paint.laid for form in sheet.forms.values() if id(form) not in used and form.parent is node):  # else a copy of it is lit by the same
            node.children.remove(form)
            form.parent = None
        big = max(sheet.thing.size for sheet in paint.laid) / _size_of(paint.laid[0].floor.begins)
        paint.shadow = (0.0, _RAMP * CRISP * big, 0.0, _RAMP * max(lamp.spreads_most(_begun) for lamp in lit.lamps)) if casters else (0.0,) * 4
        if casters and _top(lit.said.shadow.node) is not core.root:
            core.root.add(lit.said.shadow.node)
        for light in (c for c in paint.children if isinstance(c, FormLight)) if not casters else ():
            light.shadowed = 0.0


def _limbs(core, thing: Thing, of: set, there: set) -> list[FormCaster]:
    """The round limbs in what throws a shadow, in the plane it stands in: of all its shapes `of` which it is, the few that fill the most of it, those of them that
    are `there`."""
    those = frozenset(k for k, (node, _) in enumerate(thing.lies) if id(node) in of)
    if those not in thing.kept:
        thing.kept[those] = _filling([(k, on, way) for k, on in sorted(((k, thing.lies[k][1]) for k in those), key=lambda p: -p[1].body.sizes[p[1].k])[:60]
                                      if on.body.filled_by(on.k) for way in _stands(*on.body.up(on.k))])
    by: dict = {}
    for k, way in thing.kept[those]:
        by.setdefault(k, []).append([(*end[:2], 0.0, 0.0, end[4]) for end in way])
    return [_caster(core, node, on, ways, {}, lies=False) for k, ways in by.items() for node, on in [thing.lies[k]] if id(node) in there]


def _filling(all_of: list) -> list[tuple]:
    """The few that fill the most of what all of some limbs do, each with which shape it is of."""
    if not all_of:
        return []
    ends = np.array([[(*a[:2], a[4]), (*b[:2], b[4])] for _, _, (a, b) in all_of])
    grid = F.Grid((*(ends[..., :2] - ends[..., 2:]).min((0, 1)), *(ends[..., :2] + ends[..., 2:]).max((0, 1))), 96, 2)
    x, y = np.meshgrid(*grid.middles())
    a, d = ends[:, 0, :, None, None], (ends[:, 1] - ends[:, 0])[..., None, None]
    s = np.clip(((x - a[:, 0]) * d[:, 0] + (y - a[:, 1]) * d[:, 1]) / np.maximum(d[:, 0] ** 2 + d[:, 1] ** 2, 1e-12), 0, 1)
    fills = np.hypot(x - a[:, 0] - s * d[:, 0], y - a[:, 1] - s * d[:, 1]) < a[:, 2] + s * d[:, 2]
    left, chosen = fills.any(0), []
    least = .01 * left.sum()
    while len(chosen) < STAND_LIMBS and (more := (fills & left).sum((1, 2))).max() > least:
        chosen.append(k := int(more.argmax()))
        left = left & ~fills[k]
    return [(all_of[k][0], all_of[k][2]) for k in chosen]


def _begun(v) -> float:
    from palladion.rig.reads import as_it_begins

    return as_it_begins(v) if isinstance(v, Expr) else float(v)


def _moves(form) -> int:
    """How often a surface's form is moved, by the surface and by all that holds it."""
    node = form.parent
    count = isinstance(node, Path) and bool(changes(node))
    while node is not None:
        count += sum(len(node.clips(p)) + any(isinstance(v, Expr) for v in _paint._base(node, p)) for p in _PLACES)
        node = node.parent
    return count


def _let_through(core, nodes: list) -> None:
    """Has what stands before a lamp take its light from all that it lights, and the rim of a hollow take it from what is in that."""
    for paint in (n.fill_paint.node for n in nodes if "shared" in n.fill_paint.node.__dict__):
        # Known now that every clip is written: it goes with the room, as the surface does that moves least, and not with a rug that is pulled away.
        paint.comes = tuple(c if (some := paint.shared.get(id(c.stands))) is None else replace(c, stands=min(some, key=_moves)) for c in paint.comes)
    screens: dict = {}
    rims: dict = {}
    by_place = {(id(n.lit.figure), id(n.lit.body), n.lit.k): n for n in nodes}
    comes = [c for n in nodes for c in n.fill_paint.node.comes]
    spaced = {id(c.lamp) for c in comes}
    coloured = {id(s.node) for lamp in {id(lamp): lamp for n in nodes for lamp in n.lit.lamps}.values() if id(lamp._lamp) in spaced for s in lamp._screens
                if s.word == "through" and not _plain(s)}
    for picture in (p for c in comes if id(c.node) in coloured for p in (c.picture, *c.softer)):  # one that the film gives its colours has them by now
        picture.tinted, picture.mix = False, MIXES["linear"]
    highs: dict = {}  # how high over the page the middle is of what was lit at once
    for lit in {id(n.lit.body): n.lit for n in nodes if any(lamp._screens for lamp in n.lit.lamps) and n.lit.form is None and n.lit.body.drawn}.values():
        highs[id(lit.figure)] = max(highs.get(id(lit.figure), 0.0), F.DEPTH * float(lit.body.whole.max()) * lit.body.scale / 2)
    for node in nodes:
        lit, casters = node.lit, [*node.fill_paint.node.comes]
        for lamp in lit.lamps:
            if not lamp._screens or id(lamp._lamp) in spaced:
                continue
            if id(lamp) not in screens:
                screens[id(lamp)] = [Stood(core.root, lamp, screen) for screen in lamp._screens]
            if screens[id(lamp)]:
                high = lit.form.height if isinstance(lit.form, Flat) else highs.get(id(lit.figure), 0.0)
                casters += [stood.takes(0.0 if is_expr(high) else high) for stood in screens[id(lamp)]]
        if lit.sunk is not None and (rim := by_place.get((id(lit.figure), id(lit.body), lit.sunk[0]))) is not None:
            if id(rim) not in rims:
                rims[id(rim)] = _rim(rim, lit.sunk[1] * _size_of(_paint._inverse(rim.lit.now(rim))))
            if rims[id(rim)] is not None:
                picture, _ = rims[id(rim)]
                casters += [FormCaster(picture.source, picture=picture, lamp=lamp._lamp, inverse=True) for lamp in lit.lamps]
        if (deep := _depth(node)) > 0:
            up, rim = node.parent, node
            if up.parent is not None and any(c.group_part == fb.Part.Clip for c in up.children):  # it is seen inside of the opening, which is drawn beside that
                rim = next((c for c in up.parent.children if "light_opening" in c.__dict__), node)
            if id(rim) not in rims:
                rims[id(rim)] = *(_rim(rim, deep, LIPS_SOFT, LIPS_TAKE) or (None, 0.0)), deep
            picture, down, first = rims[id(rim)]
            if picture is not None:
                casters += [FormCaster(picture.source, picture=picture, height=down * deep / first, lies=True, lamp=lamp._lamp, inverse=True) for lamp in lit.lamps]
        if casters:
            paint = node.fill_paint.node
            paint.casters = (*paint.casters, *casters)


def _depth(node) -> float:
    """How far a part of a figure lies below what is about it, a tongue in a mouth: as deep as a hollow is into which so much light comes as is
    said to reach it, by half of how wide that opens (`light_opening`)."""
    from palladion.rig.reads import as_it_begins

    wide, share = node.__dict__.get("light_opening"), node.__dict__.get("light_share", (1.0, 1.0))[0]
    if wide is None or share is None:
        return 0.0
    if is_expr(share):
        try:
            share = as_it_begins(share)
        except (NotImplementedError, ValueError):  # not known then
            return wide
    return 0.0 if share >= 1 else wide * (1 / max(share, .1) - 1) ** .5


def _outlined(nodes: list, how: Callable | None = None) -> tuple | None:
    """The outline of some shapes for a caster's picture, in the nearest that holds them and can be drawn from, and how large their lengths are there."""
    from palladion.rig import joined

    ways = []
    for node in nodes:
        ways.append(way := [])
        while (node := node.parent) is not None:
            way.append(node)
    top = next((n for n in ways[0] if all(any(n is m for m in way) for way in ways)), None)
    while top is not None and top.parent is not None and any(c.group_part == fb.Part.Clip for c in top.children):  # what clips it clips the outline
        top = top.parent
    if top is None or (outline := (how or joined.flat)(top, nodes)) is None:
        return None
    size = 1.0
    for n in (nodes[0], *ways[0][:next(k for k, n in enumerate(ways[0]) if n is top)]):
        m = _paint._base(n, "scale")
        size *= 1.0 if any(isinstance(v, Expr) for v in m[:2]) else abs(float(m[0]) * float(m[1])) ** .5
    return outline, size


def _blurred(outline, sigma: float) -> SoftPicture:
    outline.parent.add(picture := SoftPicture(outline, tinted=True))
    picture.blur_sigma = sigma, sigma
    return picture


def _rim(node, depth: float, soft: float = RIM_SOFT, takes: float = 1.0) -> tuple | None:
    """The opening of a hollow, `depth` deep in the lengths of its node, blurred as light spreads by the time it is down, `soft` of that; and how deep that is where it is
    drawn. `takes`: how much of a light its rim takes."""
    if (had := _outlined([node])) is None:
        warnings.warn(f"set_light: {_paint._named(node)} is drawn by a mask or placed by a layout, and its rim throws no shadow into it", stacklevel=2)
        return None
    had[0].opacity = takes
    return _blurred(had[0], soft * depth * had[1]), depth * had[1]


class _Thrown(NamedTuple):
    """What throws a shadow: of which object, how to have it cast on another, and how thick it is; then what it `goes` with, and
    in the coordinates of that its box and how thick it is `beside` others there; `turns` as its body has them; whether it is as flat as a `sheet`; and
    the `layer` of the world that holds it, if one does."""

    of: tuple
    caster: Callable
    thick: float
    goes: object
    box: tuple | None
    beside: float
    turns: tuple = ()
    sheet: bool = False
    layer: object = None


class _Head:
    """What lies in layers on a live figure `by`, a head, for the shadows of one lit drawing. What was copied after it was lit has its body in common with the first and
    a place of its own, so what is made for one is by its figure. `named`: how one of the drawing's shapes is lit."""

    def __init__(self, by, named: Lit):
        self.by, self.named, self.base = by, named, None

    def met(self, node, on: Lit) -> None:
        """A shape of it that is there: the largest of its own drawing says how high that lies."""
        if on.k in on.body.base and (self.base is None or on.body.sizes[on.k] > self.base[1].body.sizes[self.base[1].k]):
            self.base = node, on

    @functools.cached_property
    def casting(self) -> dict:
        """The names of the layers that throw, each with its paths as they are painted: neither what lies behind it, nor its features and the inside of its hair, nor what
        the author left out (`casts`). What came after the light, or has another, goes with the rest."""
        named = {id(node) for node, _ in self.named.others}

        def said(node) -> bool | None:
            if id(node) in named:
                return True
            on = node.__dict__.get("lit")
            return on.body.objects[on.k][1] is not False if on is not None and on.figure is self.named.figure else None

        them = [(h.node, on.name, said(h.node)) for h in self.by.get_family() if getattr(h, "_bent", None) is not None and h._bent.by() is self.by
                and self.by._swells(h) and (on := self.by._layer(h)) is not None]
        here = [v for node, _, v in them if v is not None and id(node) not in named]
        rest, out = bool(here) and all(here), {}
        for node, name, v in them:
            if rest if v is None else v:
                out.setdefault(name, []).append(node)
        return out

    def paths(self, name) -> list:
        """Those of a layer, or of all of them (None)."""
        return self.casting.get(name, []) if name is not None else [node for them in self.casting.values() for node in them]


def _flat(head: _Head, name, high: float, made: dict) -> FormCaster | None:
    """What throws the outline of a layer of a head, or of all of it (None), from so `high` over what it shades: blurred as that way makes it."""
    from palladion.rig import joined

    by, paths = head.by, head.paths(name)
    of = id(by), *map(id, paths)
    if of not in made:
        made[of] = joined.flat(by.node, paths) if paths else None
    if (outline := made[of]) is None:
        return None
    if (key := (of, high)) not in made:
        made[key] = _blurred(outline, LAYER_BLUR * high)
    return FormCaster(outline, picture=made[key], height=high, lies=True, far=LAYER_FAR * high)


class _Ridge(NamedTuple):
    caster: FormCaster
    reach: float


def _ridges(core, head: _Head, made: dict) -> list[_Ridge]:
    """What stands out of a head's own drawing by itself, a jaw over its neck: capsules, by how high the form lies there that it is lit by, and how far each
    shades it. It is there where the shapes that throw cover it, whatever else the head is drawn of."""
    if head.base is None:
        return []
    (node, on), by = head.base, head.by
    body, out = on.body, []
    throw = body.base & body.casting
    for way in by._ridges(lambda at: body.holds(body.base, *at)) if throw else ():
        if throw != body.base and not all(body.holds(throw, x, y) for x, y, *_ in way):
            continue
        if (key := (id(by), id(body), "ridge", *(p[:3] for p in way))) not in made:
            grid, z, low, high = body.own(on.k)
            z, at, thick = low + z * ((high - low) / 65535), np.array([p[:2] for p in way], float), [float(p[2]) for p in way]
            tops = [float(grid.seen(z, np.array(x), np.array(y))) + up for x, y, _, up in way]
            by.node.add(form := FormNode([FormPiece("capsule", (k, k + 1), flat=F.DEPTH) for k in range(len(way) - 1)],
                                         [(x, y, F.DEPTH * (top - r), r) for (x, y), top, r in zip(ride(node, at, own=False), tops, thick)]))
            bring(core.root, node, form)
            made[key] = _Ridge(FormCaster(by.node, form), 2 * SHADOW_REACH * max(thick))
        out.append(made[key])
    return out


def _in_turn(a: tuple, b: tuple) -> bool:
    """Whether two drawings are two of one thing's (`Body.turns`), of which one at a time is seen."""
    return any(of == by and one != other for of, one in a for by, other in b)


def _goes_with(node) -> tuple:
    """The nearest from a node upwards that moves, turns, grows or bends, or None, and the map from the node's coordinates to those
    in it: what goes with the same stays as it lies beside one another."""
    from palladion.mobject.frame import linear_of

    m = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
    if changes(node):
        return node, m
    while node is not None:
        if any(node.clips(p) or any(isinstance(v, Expr) for v in _paint._base(node, p)) for p in _PLACES) or any(node.base("skew")):
            break
        L, t = linear_of(node), node.base("translation")
        if abs(L[2, 0]) + abs(L[2, 1]) > 1e-9 or isinstance(node.parent, (Flex, Grid)):  # out of the page, or where a layout puts it
            break
        m, node = _paint._through(tuple(map(float, (L[0, 0], L[1, 0], L[0, 1], L[1, 1], t[0], t[1]))), m), node.parent
    return node, m


def _size_of(m: tuple) -> float:
    """How much larger a map makes things."""
    return abs(m[0] * m[3] - m[1] * m[2]) ** .5


def _box(lines: list, m: tuple) -> tuple | None:
    """Where outlines reach, by a map."""
    if not lines:
        return None
    p = np.vstack(lines) @ np.reshape(m[:4], (2, 2)) + m[4:]
    return p.min(0), p.max(0)


def _near(a: tuple | None, b: tuple | None, far: float) -> bool:
    """Whether two boxes are less than `far` apart, or one isn't known."""
    return a is None or b is None or bool((np.maximum(a[0] - b[1], b[0] - a[1]) < far).all())


def _caster(core, node, on: Lit, ways: list, made: dict, lies: bool) -> FormCaster:
    """The capsules `ways` of a drawing as `node` has them now. What `lies` stands over whatever it is moved before, and else as high
    as it was drawn."""
    if lies not in made:
        inner, bent = _paint._inverse(on.now(node)), node.__dict__.get("bent")
        size = abs(inner[0] * inner[3] - inner[1] * inner[2]) ** .5
        if bent is not None:  # as many as the bend needs
            ways = [q for a, b in ways for q in _pieces(np.array(a), np.array(b), cuts(node, a[:2], b[:2], .25 * (a[4] + b[4]) / 2))]
        at: dict = {}
        pieces = [FormPiece("capsule", tuple(at.setdefault(end, len(at)) for end in way), flat=F.DEPTH) for way in ways]
        ends = np.array(list(at), float)
        a, b, c, d, e, f = inner
        places = ends[:, :2] @ np.array([[a, b], [c, d]]) + (e, f) if bent is None else ride(node, ends[:, :2])
        node.add(form := FormNode(pieces, [(x, y, (up if lies else on + up) * size, r * size) for (x, y), (_, _, on, up, r) in zip(places, ends)]))
        if bent is not None:
            bring(core.root, node, form)
        made[lies] = FormCaster(node, form, lies=lies, filled=True)
    return made[lies]


def _sheet(nodes: list, high: float, or_else: Callable, made: dict, lies: bool) -> FormCaster:
    """The outline of shapes as they are now, `high` over whatever they are moved before: for what no few capsules fill."""
    if "caster" not in made:
        had = _outlined(nodes)
        made["caster"] = had and FormCaster(had[0], picture=_blurred(had[0], LAYER_BLUR * high * had[1]), height=high * had[1], lies=True)
    return made["caster"] or or_else(lies)


def _pieces(a: np.ndarray, b: np.ndarray, at: Sequence[float]) -> list[tuple]:
    """A capsule cut at some shares of its way."""
    ends = [tuple(map(float, a + (b - a) * k)) for k in at]
    return list(zip(ends, ends[1:]))


def _now(node) -> tuple:
    """A node's colour: numbers where it stays."""
    c = node.base("fill_color")
    still = not node.clips("fill_color") and not any(isinstance(v, Expr) for v in c)
    return tuple(map(float, c)) if still else tuple(node.read("fill_color", k) for k in range(3))



def _part(a, b):
    """What a light `b` is multiplied by to be `a`, which is no more; all of them encoded."""
    a, b = _lamp._linear(a), _lamp._linear(b)
    if is_expr(a) or is_expr(b):
        much = a / X.maximum(b, 1e-6)
        return X.where(much <= .0031308, 12.92 * much, 1.055 * X.maximum(much, 1e-6) ** (1 / 2.4) - .055)
    much = a / b if b > 0 else 1.0
    return 12.92 * much if much <= .0031308 else 1.055 * much ** (1 / 2.4) - .055


def _on(node, paint) -> None:
    """Has the light on a shape shine on what is there, or on nothing where a palette says it all."""
    lit, dark = paint.by, lambda c: c[:3]  # noqa: E731
    if (share := _share_of(node)) is not None:
        around = HOLLOW + (1 - HOLLOW) * (X.minimum(share, 1.0) if is_expr(share) else min(share, 1.0))
        dark = lambda c: tuple(v * around for v in c[:3])  # noqa: E731
    if paint.wide is not None and share is not None:
        paint.gain = share
    if lit.palette is None:
        paint.fill_color, own = _now(node), node.fill_paint
        if own is not None:  # it lies as it did on the shape
            paint.base_paint = own if not callable(own.place) else replace(own, place=lambda _: own.placed(node))
        paint.shade, paint.shade_sheen = dark(lit.said.shade), F.SHADE_SHEEN
        return
    paint.fill_color = shade = dark(lit.palette.shade)
    if paint.wide is not None:  # which shines on the shape's colour in the light, and that isn't known from its shade
        paint.fill_color = tuple(X.maximum(a, b) if is_expr(a) or is_expr(b) else max(a, b) for a, b in zip(lit.palette.light, shade))
        paint.shade = tuple(_part(a, b) for a, b in zip(shade, paint.fill_color))
    for light in (c for c in paint.children if isinstance(c, FormLight) and c.on_base is not None):
        # Another lamp shines on the shape's own colour, which the palette's shade has taken the place of.
        color = tuple(map(fold, F.shone_on(_now(node), light.lamp.fill_color, light.on_base)))
        light.on_base = None
        for stop in light.children[0].children:
            stop.fill_color = color
