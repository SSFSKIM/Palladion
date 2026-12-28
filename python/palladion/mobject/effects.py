"""Shadows, glows and blurs: what an object casts (C2; package.fbs SoftPicture).

Each is a blurred picture of what the object's node draws, laid beside it in the same place of the paint order: a path
(`WholePicture`) painted with a `SoftPicture` whose source is the object's own node. The engine makes that picture anew
wherever the object's drawing changes and carries the object's place, presence and opacity into it, so a fade, a move, a
`Create` or a turn needs nothing here. A handle lists these nodes in `_laid_under` and `_over`, and `handle._walk` places them
beside its own node, whoever holds it. They are no members, and count in no box.

What an author says of them in numbers is held by the nodes: a colour and an opacity by the path, the rest by a tracker
under it, so each animates like any property. `tie` writes how the picture follows from those numbers:

- A length is the scene's, whatever the object is scaled by, so a blur in the object's own coordinates is divided by its
  scale, and one of an object that leans is made outside it (`_upright`). (A layer above it does scale it: that is a picture
  being made larger.)
- An offset is the scene's too: an object that turns, or whose layer turns, keeps its shadow on the same side. A path
  painted with a picture lies where the source lies, whatever its own translation, and its paint's `place` acts in its own
  coordinates. So its angle and scale are the offset's direction and length, and `place` moves the picture one to the right.
- A glow brighter than one picture is several draws of the same one, each adding light.

An object and what it casts fade as one picture: else the shadow would show through a card that fades. Everything that
writes and reads an object's opacity knows its node, so they become one only when the package is written (`gather`): a group
round them takes the node's opacity, its place in the paint order and its blend. The engine draws no picture for such a
group while nothing about it fades.

A blurred object is not drawn itself (its node is a source, `Part.Source`): its picture is drawn in its stead."""

from __future__ import annotations

import itertools
import math
import weakref
from dataclasses import dataclass, fields, replace
from typing import NamedTuple

from palladion import expr as X
from palladion.core import Density, ExprPath, Group, Node, PaintUse, SoftPicture, Tracker, WholePicture
from palladion.ir import schema_fb as fb
from palladion.theme.colors import ManimColor, _live, is_color, srgb_to_linear
from palladion.theme.tokens import has, named, token

from . import stepping as _stepping
from .stepping import CALL
from .values import fold, is_expr

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
_WHOLE = {int(p.pid): name for name in ("opacity", "layer_opacity", "z_index", "paint_rank", "paint_order", "brightness") for p in [getattr(Group, name)]}
_SOLID = frozenset((fb.NodeKind.Surface, fb.NodeKind.SurfaceMark, fb.NodeKind.SubdivMesh, fb.NodeKind.VolumeField, fb.NodeKind.PointSplatCloud,
                    fb.NodeKind.ImplicitExpr, fb.NodeKind.Sliced4D, fb.NodeKind.Camera, fb.NodeKind.Light, fb.NodeKind.Density,
                    fb.NodeKind.Lines, fb.NodeKind.Tracker))
_IN_SPACE = (fb.NodeKind.Surface, fb.NodeKind.Lines)  # whose glow is the node's own, and no picture beside it
_CONTAINERS = (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer)
_LEAST = .02  # of an object's own size: under it a blur gets smaller with it, for a picture has some size
_DRAWS = 8
_FAR = 1000.0  # how far the sheet of an inner shadow reaches


def _number(what: str, v, least: float | None = 0.0):
    v = fold(named(v, what, "number"))
    if is_expr(v):
        return v
    if isinstance(v, bool) or not isinstance(v, (int, float)) and not hasattr(v, "__float__"):
        raise TypeError(f"{what} is a number, not {v!r}")
    v = float(v)
    if not math.isfinite(v) or least is not None and v < least:
        raise ValueError(f"{what} is a number{'' if least is None else f' from {least:g}'}, not {v!r}")
    return v


def _paint_color(c):
    from .style import _paint_color

    return _paint_color(c)


def _one_color(what: str, c, later: bool = False):
    if later and isinstance(c, str) and not is_color(c) and not has(c):
        return c  # a token of a theme that is still being written, `P.Theme(ink=..., shadow=P.Shadow(color="ink"))`
    c = _paint_color(c)
    if not isinstance(c, (ManimColor, tuple)):
        raise NotImplementedError(f"{what} has one colour, not {c!r}")
    return c


@dataclass(frozen=True)
class Shadow:
    """The shadow of what an object draws: a wide one, whose `opacity`, `blur` (the Gaussian's standard deviation) and
    `offset` these are, both lengths in units of the scene, and a narrow one that holds the object to what it lies on and
    keeps its proportion to the wide one. `strength` makes both darker or lighter. In a list each is one shadow, as it says;
    so is one that is `inner=True`, which falls inside the object. `atop=True`: it falls on what its layer or its figure has
    drawn below, an arm's on the coat, and on nothing beyond."""

    color: object = "#000000"
    opacity: object = .34
    blur: object = .22
    offset: tuple = (0.0, -.19)
    strength: object = 1.0
    inner: bool = False
    atop: bool = False

    def __post_init__(self):
        put = lambda name, v: object.__setattr__(self, name, v)  # noqa: E731
        put("color", _one_color("a shadow", self.color, later=True))
        put("opacity", _number("a shadow's opacity", self.opacity))
        put("blur", _number("a shadow's blur", self.blur))
        put("strength", _number("a shadow's strength", self.strength))
        offset = tuple(self.offset)
        if len(offset) not in (2, 3):
            raise ValueError(f"a shadow's offset is (right, up), not {self.offset!r}")
        put("offset", tuple(_number("a shadow's offset", v, None) for v in offset[:2]))


@dataclass(frozen=True)
class Glow:
    """Light round what an object draws, in its own colours or in `color`. `size` is how far it spreads, in units of the
    scene, and .148 where nobody says it, or for a solid as wide as the solid is; `strength` how bright it is; `white`, from 0
    to 1, how nearly white the object itself turns, as a neon tube's middle does, while its light keeps the colour;
    `mix="linear"` spreads bright colours further, of what is drawn in 2D. A line in space glows as a stroke does, as wide on the
    screen wherever it stands; it lights nothing beside it."""

    color: object = None
    size: object = None
    strength: object = 1.0
    white: object = 0.0
    mix: str = "srgb"

    def __post_init__(self):
        put = lambda name, v: object.__setattr__(self, name, v)  # noqa: E731
        if self.color is not None:
            put("color", _one_color("a glow", self.color, later=True))
        if self.size is not None:
            put("size", _number("a glow's size", self.size))
        put("strength", _number("a glow's strength", self.strength))
        if not is_expr(self.strength) and self.strength * GLOWS[1][1] > _DRAWS:
            raise ValueError(f"a glow's strength is up to {_DRAWS / GLOWS[1][1]:.1f}, not {self.strength:g}")
        put("white", _number("a glow's white", self.white))
        if not is_expr(self.white) and self.white > 1:
            raise ValueError(f"a glow's white is from 0 to 1, not {self.white:g}")
        if self.mix not in ("srgb", "linear"):
            raise ValueError(f'a glow mixes in "srgb" or "linear", not {self.mix!r}')


# The owner's choices (2026-12-23 and 24). A glow is two pictures: how wide each is, as a share of the glow's size, and how bright.
GLOWS = ((.25, .75 * 2.1), (1.0, 1.15 * 2.1))
_SIZE = .148
_WHITE = 2  # the place after those: the object's own shape in white, over it
# A shadow is a wide one, and a narrow one that holds the object to what it lies on.
SHADOWS = (Shadow(), Shadow(opacity=.25, blur=.044, offset=(0.0, -.037)))


class Cast(NamedTuple):
    """One of an object's pictures: its draws, first the one that holds the paint and the numbers; the tracker of its
    lengths; the tracker of a shadow's offset; its place in GLOWS, or _WHITE; what about it can't change; and whether it is an inner
    shadow, whose draw is all of the plane but the blurred, moved shape, laid on the object alone (BlendMode.Atop)."""

    kind: str
    draws: tuple
    lengths: Tracker
    offset: Tracker | None = None
    share: int = 0
    fixed: tuple = ()
    inner: bool = False

    @property
    def over(self) -> bool:
        """Does it lie over the object, not under it?"""
        return self.inner or self.share == _WHITE


def _is_atop(node) -> bool:
    """Whether it is a shadow that falls on what is drawn below its object, and not beyond."""
    return node.casts == "shadow" and node.blend == fb.BlendMode.Atop and not node.fill_paint.node.inverse


def _pair(v: tuple) -> tuple:
    return tuple(map(fold, v))


glows_made = False  # whether anything here ever glowed


def _draws(strength, share: int) -> int:
    v = fold(strength)
    if share == _WHITE:
        return 1
    return _DRAWS if is_expr(v) else max(1, min(_DRAWS, math.ceil(v * GLOWS[share][1] - 1e-9)))


def _node(paint, blend) -> WholePicture:
    node = WholePicture(paint, type_name="Cast", fill_rule="nonzero")
    node.stroke_opacity, node.stroke_width, node.fill_opacity, node.blend = 0.0, 0.0, 1.0, blend
    return node


def _glow_in_space(node):
    """What knows the glow of a solid, or of a line in space."""
    from palladion.three_d import air, line_glow

    return line_glow if node.KIND == fb.NodeKind.Lines else air


# -- making them -------------------------------------------------------------------------------------------------------
def _made(source, kind: str, spec=None, share: int = 0, like: tuple | None = None, inner: bool = False, atop: bool = False) -> Cast:
    """A picture of `source` that nobody sees yet, with the numbers `spec` says of it otherwise."""
    global glows_made
    glows_made = glows_made or kind == "glow"
    if source.KIND in _IN_SPACE:
        return _glow_in_space(source).glow_of(source, spec, share, _fixed(spec, share))
    lengths = Tracker(label=kind)
    offset = Tracker(label="offset") if kind == "shadow" else None
    fixed = () if spec is None else _fixed(spec, share)
    tinted = kind == "shadow" or share == _WHITE or kind == "glow" and spec is not None and spec.color is not None
    paint = SoftPicture(source, tinted=tinted, mix=spec.mix if kind == "glow" and spec is not None and share != _WHITE else "srgb")
    if like is not None:
        paint.tinted, paint.mix = like
    inner, atop = inner or getattr(spec, "inner", False), atop or getattr(spec, "atop", False)
    if inner:
        paint.inverse = True
        first = ExprPath([fb.PathVerb.MoveTo, *[fb.PathVerb.LineTo] * 3, fb.PathVerb.Close], [(0.0, 0.0)] * 4, type_name="Cast",
                         fill_rule="nonzero")
        first.stroke_opacity, first.stroke_width, first.fill_opacity, first.blend = 0.0, 0.0, 1.0, fb.BlendMode.Atop
        first.fill_paint = PaintUse(paint, (1.0, 0.0, 0.0, 1.0, 1.0, 0.0), "user")
    else:
        first = _node(paint, fb.BlendMode.Atop if atop or share == _WHITE else fb.BlendMode.Plus if kind == "glow" else fb.BlendMode.Normal)
    if share == _WHITE:
        first.fill_color = (1.0, 1.0, 1.0)
    first.add(paint, lengths, *([offset] if offset is not None else ()))
    first.casts = kind
    cast = Cast(kind, (first,), lengths, offset, share, fixed, inner)
    if spec is not None:
        for n, prop, v in _values(cast, replace(spec, **{name: 0.0 for name in (("opacity", "strength") if kind == "shadow" else ("strength", "white"))})):
            setattr(n, prop, v if len(v) > 1 else v[0])
    return cast


def _fixed(spec, share: int = 0) -> tuple:
    return (spec.inner, spec.atop) if isinstance(spec, Shadow) else ("white",) if share == _WHITE else (spec.color is not None, spec.mix)


def enough(cast: Cast, count: int) -> Cast:
    """The cast with as many draws."""
    first = cast.draws[0]
    more = [_node(first.fill_paint.node, fb.BlendMode.Plus) for _ in range(count - len(cast.draws))]
    for n in more:
        n.casts = "glow"
    return cast._replace(draws=(*cast.draws, *more)) if more else cast


def _values(cast: Cast, spec, names=None) -> list:
    """What the nodes of `cast` hold for `spec`, as (node, property, components): for all of it, or for `names` of it."""
    def said(*of) -> bool:
        return names is None or any(n in names for n in of)

    if cast.share == _WHITE:
        return [(cast.lengths, "value", (0.0, spec.white))] if said("white") else []
    out = []
    if said("color") and spec.color is not None and isinstance(cast.draws[0], Tracker):  # a line's: `line_glow`
        r, g, b = tuple(spec.color)[:3]
        out += [(cast.draws[0], "value", (r, g)), (cast.offset, "value", (b, 0.0))]
    elif said("color") and spec.color is not None:
        out.append((cast.draws[0], "base_color", srgb_to_linear(tuple(spec.color)[:3])) if isinstance(cast.draws[0], Density) else
                   (cast.draws[0], "fill_color", tuple(spec.color)[:3]))
    if cast.kind == "shadow":
        if said("opacity", "strength"):
            v = fold(spec.opacity * spec.strength)
            out.append((cast.draws[0], "fill_opacity", (X.minimum(v, 1.0) if is_expr(v) else min(v, 1.0),)))
        if said("blur"):
            out.append((cast.lengths, "value", (spec.blur, 0.0)))
        if said("offset"):
            out.append((cast.offset, "value", tuple(spec.offset)))
    elif said("size", "strength"):
        out.append((cast.lengths, "value", (spec.size, spec.strength)))
    return out


# -- how they follow from the numbers --------------------------------------------------------------------------------------
def tie(h, apart: bool = True) -> None:
    """Writes how the pictures of `h` follow from its numbers and from where it stands now. `apart`: one drawn in several
    pieces is refused."""
    casts = h.__dict__.get("_casts")
    if not casts or h.node is None:
        return
    if h.node.KIND in _IN_SPACE:
        return _glow_in_space(h.node).tie_glow(h, casts.get("glow", ()))
    src, blur = h.node, casts.get("blur")
    for kind in casts:
        if apart and casts[kind]:
            _refuse_apart(h, kind)
    size = [measure(src, k) for k in (0, 1)]
    away = None
    for cast in _all(casts):
        first, own = cast.draws[0], cast.lengths.read("value", 0)
        if cast.share == _WHITE:
            first.fill_opacity = X.minimum(X.maximum(cast.lengths.read("value", 1), 0.0), 1.0)
        elif cast.kind == "glow":
            own = own * GLOWS[cast.share][0]
            for k, n in enumerate(cast.draws):
                if k and first.fill_paint.node.tinted:
                    n.fill_color = tuple(first.read("fill_color", c) for c in range(3))
                n.fill_opacity = X.minimum(X.maximum(cast.lengths.read("value", 1) * GLOWS[cast.share][1] - float(k), 0.0), 1.0)
        if blur is not None and cast is not blur:  # of what is seen, which is blurred already
            own = X.sqrt(own * own + blur.lengths.read("value", 0) * blur.lengths.read("value", 0))
        first.fill_paint.node.blur_sigma = tuple(own / s for s in size)
        if cast.offset is not None:
            away = _above(src) if away is None else away
            x, y = _into(away, cast.offset.read("value", 0), cast.offset.read("value", 1))
            length = X.maximum(X.sqrt(x * x + y * y), 1e-4)
            first.angle, first.scale = X.arctan2(y, x), (length, length, 1.0)
            if cast.inner:
                far = _FAR / length
                first.points = tuple(X.lift(v) for v in (-far, -far, far, -far, far, far, -far, far))
            elif first.fill_paint.place is None:
                first.fill_paint = PaintUse(first.fill_paint.node, (1.0, 0.0, 0.0, 1.0, 1.0, 0.0), "user")


# -- an object that turns into another ------------------------------------------------------------------------------------
_SHADOWS: weakref.WeakSet = weakref.WeakSet()  # every `CastShadow`


def settle_shadows(scene, in_place) -> None:
    """Has each shadow in the core `scene` be of what is drawn in its object's place too, once the object has turned into
    another, as the package is written. `in_place`: `(a node, the one it takes the place of)`."""
    nodes, stack = [], [scene.root]
    while stack:
        nodes.append(n := stack.pop())
        stack.extend(n.children)
    by_node, on, after = {id(s.node): s for s in _SHADOWS}, {id(n) for n in nodes}, {}
    for n, source in in_place:
        if id(n) in on:
            after.setdefault(id(source), []).append(n)
    shadows = [s for n in nodes if (s := by_node.get(id(n))) is not None]
    thrown = {id(s.source) for s in shadows}  # what has its own
    for s in shadows:
        more = [s.source]
        seen = {id(s.source)}
        for x in more:
            for y in after.get(id(x), ()):
                if id(y) not in seen and id(y) not in thrown:
                    seen.add(id(y))
                    more.append(y)
        s._settle(*more)


def cast_by(h) -> list:
    """The pictures that the object `h` casts."""
    return [] if h is None else _all(h.__dict__.get("_casts") or {})


def matched(mine: list, others: list) -> list:
    """`(one of mine, the one of the others that is like it)`: None on the side that has none."""
    pairs, left = [], list(others)
    for c in mine:
        like = next((d for d in left if (d.kind, d.fixed, d.share) == (c.kind, c.fixed, c.share)), None)
        left = [d for d in left if d is not like]
        pairs.append((c, like))
    return pairs + [(None, d) for d in left]


def unseen(h, like: Cast) -> Cast:
    """A picture of `h` as `like` is one of its object, with no number yet and so not seen."""
    of = like.draws[0].fill_paint.node
    cast = enough(_made(h.node, like.kind, None, like.share, (of.tinted, of.mix), like.inner,
                        _is_atop(like.draws[0]))._replace(fixed=like.fixed), len(like.draws))
    if like.kind == "shadow":
        cast.draws[0].fill_opacity = 0.0
    return cast


def give(h, casts: list) -> None:
    """`h` casts `casts` from here on: `_list` has them placed."""
    kinds: dict = {}
    for c in sorted(casts, key=lambda c: (1, 0, 2)[c.share]):  # the wide light first
        kinds.setdefault(c.kind, []).append(c)
    h.__dict__["_casts"] = {**(h.__dict__.get("_casts") or {}), **{k: v[0] if k == "blur" else tuple(v) for k, v in kinds.items()}}
    under, over = ([n for c in _all(h.__dict__["_casts"]) if c.over is inner for n in c.draws] for inner in (False, True))
    mine = {id(n) for n in h.__dict__.get("_cast_nodes", ())}
    h.__dict__["_laid_under"], h.__dict__["_laid_over"] = (
        [*its, *(n for n in h.__dict__.get(name, ()) if id(n) not in mine)] for name, its in (("_laid_under", under), ("_laid_over", over)))
    h.__dict__["_cast_nodes"] = [*under, *over]


def parts(cast: Cast) -> list:
    """What a picture has numbers in: which node of one like it, its own nodes, the property, and which component being
    0 hides it."""
    first = lambda c: c.draws[0]  # noqa: E731
    out = [(lambda c: c.lengths, (cast.lengths,), "value", {"glow": 1, "blur": 0}.get(cast.kind))]
    if cast.draws[0].fill_paint.node.tinted:
        out.append((first, cast.draws[:1], "fill_color", None))
    if cast.kind == "shadow":
        out.append((first, cast.draws[:1], "fill_opacity", 0))
        out.append((lambda c: c.offset, (cast.offset,), "value", None))
    return out


def gather(scene) -> None:
    """Puts each object of the core `scene` that casts something, and what it casts, in a group that fades as one, as the
    last thing before the package is written."""
    from palladion.expr import Op

    from palladion.timeline.view import replace_reads

    root = scene.root
    leaned, stack = {}, [root]  # the pictures of each node that leans, by the node: `_upright`
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if isinstance(n, SoftPicture) and (n.source.clips("skew") or any(is_expr(v) or v for v in n.source.base("skew"))):
            leaned.setdefault(id(n.source), []).append(n)
    lifted, stack = {}, [root]
    while stack:
        up = stack.pop()
        stack.extend(up.children)
        at = {id(c): c for c in up.children}
        cast: dict[int, list] = {id(c): [] for c in up.children if id(c) in leaned}  # by the node it is of
        for c in up.children:
            if c.casts is not None and isinstance(getattr(getattr(c, "fill_paint", None), "node", None), SoftPicture):
                src = c.fill_paint.node.source
                if id(src) in at and src.group_part in (fb.Part.Content, fb.Part.Mask):
                    cast.setdefault(id(src), []).append(c)
            elif "fades_as_one" in vars(c):  # what lies beside a part of it fades with it (`timeline.named_order`)
                cast.setdefault(id(c), [])
        if not cast:
            continue
        mine = {id(c) for cs in cast.values() for c in cs}
        out = []
        for c in up.children:
            if id(c) in mine:
                continue
            if id(c) not in cast:
                out.append(c)
                continue
            its = [n for n in up.children if n is c or any(n is x for x in cast[id(c)])]
            below, its = [n for n in its if n is not c and _is_atop(n)], [n for n in its if n is c or not _is_atop(n)]
            whole = len(its) > 1 or id(c) in leaned
            for n in below:  # what they fall on is not in the group
                _beneath(n, c, faded=whole)
            out += below
            if not whole:
                out.append(c)
                continue
            group = _together(c, up, its)
            if id(c) in leaned:
                _upright(c, leaned[id(c)])
            lifted[id(c)] = group
            out.append(group)
        up.children[:] = out
    if not lifted:
        return
    stack = [root]
    while stack:  # what is drawn beside one of them is drawn beside it with all it casts
        n = stack.pop()
        stack.extend(n.children)
        if n.order_by:
            n.order_by = tuple((lifted.get(id(o), o), behind) for o, behind in n.order_by)

    def leaf(e):
        if e.op == Op.Read and e.owner.channel == "property" and (group := lifted.get(id(e.owner.node))) is not None and \
                (name := _taken(group.parent).get(e.owner.property)) is not None:
            return group.read(name, e.owner.component, captured=e.owner.captured)
        return None

    replace_reads(root, leaf)
    scene.stand_in(lifted)


def _beneath(shadow, src, faded: bool) -> None:
    """Puts a shadow that falls on what is below `src` right under it in the paint order. `faded`: a group is to take the object's
    opacity, which the shadow's picture then lacks."""
    shadow.give(Group(), _WHOLE.values())
    shadow.order_by = src.order_by
    stated = src.stated_properties()
    said = {name for name in _WHOLE.values() if name in stated or src.clips(name)}
    for name in said - {"opacity", "layer_opacity"}:
        setattr(shadow, name, src.read(name) if src.clips(name) else src.base(name))
    if faded and (much := [src.read(name) for name in ("opacity", "layer_opacity") if name in said]):
        shadow.opacity = math.prod(much)


def _taken(up) -> dict:
    """What the group takes from the object, by property: in a layout, its offset from its slot too."""
    return {**_WHOLE, int(Group.translation.pid): "translation"} if up.KIND in _CONTAINERS else _WHOLE


def _together(src, up, nodes: list) -> Group:
    if up.KIND in _CONTAINERS:
        _as_item(src, up)
    group = Group(type_name="Whole")
    group.site, group.isolate, group.layout_item = src.site, True, src.layout_item
    group.group_part, group.blend, group.order_by = src.group_part, src.blend, src.order_by
    blurred = any(getattr(n, "casts", None) == "blur" for n in nodes)
    src.group_part, src.blend, src.layout_item = fb.Part.Source if blurred else fb.Part.Content, fb.BlendMode.Normal, None
    src.order_by = ()
    group.shown_frame, group.own_time = src.shown_frame, src.own_time  # what it casts with it
    src.shown_frame = src.own_time = None
    for n in nodes:
        n.give(group if n is src else Group(), _taken(up).values())
        n.parent = group
    group.children[:], group.parent = nodes, up
    # An inner shadow lies on the object, and not on what the object casts beneath itself.
    first = nodes.index(next((n for n in nodes if getattr(n, "casts", None) == "blur"), src))
    if first and any(n.blend == fb.BlendMode.Atop and n.fill_paint.node.inverse for n in nodes if n.casts == "shadow"):
        own = Group(type_name="Own")
        own.site, own.isolate, own.parent, own.children[:] = src.site, True, group, nodes[first:]
        for n in own.children:
            n.parent = own
        group.children[first:] = [own]
    return group


def _upright(src, pictures: list) -> None:
    """Has the `pictures` of `src`, which leans, be of a group that holds it alone and stands where it does: a blur is as wide as
    it says along the two axes of what it is of, and round only where these are square."""
    from palladion.expr import Op

    from palladion.timeline.view import replace_reads

    def leaf(e):
        return X.read(replace(e.owner, node=group)) if e.op == Op.Read and e.owner.channel == "world" and e.owner.node is src else None

    up, group = src.parent, Group(type_name="Upright")
    group.site, group.parent, group.group_part = src.site, up, src.group_part
    up.children[next(i for i, c in enumerate(up.children) if c is src)] = group
    group.children[:], src.parent, src.group_part = [src], group, fb.Part.Content
    for p in pictures:
        p.source = group
        if vars(p).get("by_the_scene"):  # it goes by where that lies in the scene
            replace_reads(p, leaf)
        else:
            p.blur_sigma = tuple(v * measure(src, k) for k, v in enumerate(p.base("blur_sigma")))


def measure(src, k: int):
    """How long a unit along axis `k` of what a blur is of is outside it."""
    return X.maximum(abs(src.read("scale", k)), _LEAST)


def _above(node) -> tuple | None:
    """How what `node` is drawn in lies in the scene, as (a, b, c, d) in columns, or on the card in the world that it lies on: a
    sheet of its own, on which a shadow falls to the same side however the card stands. None where it is drawn in that itself."""
    from .embed import _card_above
    from .membership import _is_root

    up, card = node.parent, _card_above(node)
    return None if up is None or up is card or _is_root(up) else tuple(up.read_world(k, frame=card) for k in (0, 1, 4, 5))


def _into(m: tuple | None, x, y) -> tuple:
    """A vector of the scene in coordinates that lie in it as `m` says, longer by their size."""
    if m is None:
        return x, y
    a, b, c, d = m
    det = a * d - b * c
    flat = abs(det) < 1e-9
    k = X.sqrt(abs(det)) / X.where(flat, 1.0, det)
    return X.where(flat, x, k * (d * x - c * y)), X.where(flat, y, k * (a * y - b * x))


def _all(casts: dict) -> list:
    return [*casts.get("shadow", ()), *casts.get("glow", ()), *([casts["blur"]] if casts.get("blur") is not None else ())]


def _list(h) -> None:
    """Lists the pictures of `h` for whoever places its node, and has them placed."""
    from .handle import settling
    from .membership import follow

    casts = h.__dict__["_casts"]
    if h.node.KIND in _IN_SPACE:  # its glow is its node's child
        kept = {id(n) for c in _all(casts) for n in (*c.draws, c.lengths, c.offset)}
        for n in [n for n in h.node.children if getattr(n, "casts", None) == "glow" and id(n) not in kept]:
            h.node.children.remove(n)
            n.parent = None
        return
    mine = {id(n) for n in h.__dict__.get("_cast_nodes", ())}
    give(h, cast_by(h))
    kept = {id(n) for n in h.__dict__["_cast_nodes"]}
    up = h.node.parent
    for n in [n for n in (up.children if up is not None else ()) if id(n) in mine - kept]:
        up.children.remove(n)
        n.parent = None
    with settling():
        for p in [ref() for ref in h._parents.values()]:
            if p is not None:
                follow(p)


def _as_item(src, up) -> None:
    """An item of a layout is laid out as a group is, by the box of what it draws: so a text has the lines its container
    gives it written out (as `layout/lettered.py` does), and a layout in a layout, which a group cannot size, is refused."""
    from palladion.layout import lettered
    from palladion.layout.reach import width_reaches

    owner = up.__dict__.get("_palladion_owner")
    if src.KIND in _CONTAINERS:
        raise NotImplementedError(f"a layout in {owner!r} has a shadow, a glow or a blur of its own: give it to what the layout "
                                  "holds, or to a card behind it")
    text = next((h for h, n in owner._held_items() if n is src), None) if src.KIND == fb.NodeKind.Text and owner is not None \
        and hasattr(owner, "_held_items") else None
    if text is not None and (giver := width_reaches(text)) is not None:
        src.source = lettered._source(owner, text, giver)


# -- what an author says of them ---------------------------------------------------------------------------------------------
def _specs(kind: str, given, changes: dict, now: tuple, like: tuple, size=None) -> tuple:
    """What an object has once an author says `given` and `changes` of it, which has `now`, and what its shadows are in
    proportion to: `like`, as they were first given. `size`: how large a glow is that says nothing of it."""
    one = Shadow if kind == "shadow" else Glow
    if given is True and has(kind) or isinstance(given, str) and has(given):  # the theme's own, or one it names
        name = kind if given is True else given
        if not isinstance(got := token(name), one) and not _live(got):
            raise TypeError(f"the token {name!r} is no {one.__name__.lower()} and no colour, and a {kind} is one or has one")
        given = got
    if isinstance(given, (Shadow, Glow, list, tuple)):  # a colour it has by a name nobody knew where it was made
        given = _with_colors(given)
    if given is None and changes and now:
        first, rest = now[0], []
        new = replace(first, **changes)
        for s, was in zip(now[1:], like[1:], strict=True):  # each in the proportion it has to the first
            of = {"offset": _turned, "color": lambda a, b, c: c, "atop": lambda a, b, c: c}
            rest.append(replace(s, **{name: of.get(name, _in_proportion)(getattr(like[0], name), getattr(was, name),
                                                                         getattr(new, name)) for name in changes}))
        return (new, *rest), like
    if given is None or given is True:
        given = SHADOWS if kind == "shadow" else (Glow(),)
    elif given is False:
        given = ()
    elif isinstance(given, Shadow) and one is Shadow and not given.inner:
        changes = {f.name: getattr(given, f.name) for f in fields(Shadow) if f.name != "inner"} | changes
        given = SHADOWS
    elif isinstance(given, one):
        given = (given,)
    elif isinstance(given, (list, tuple)) and all(isinstance(s, one) for s in given):
        given = tuple(given)
    elif isinstance(given, (Shadow, Glow, list)) or isinstance(given, (int, float)):
        raise TypeError(f"{kind} is True, a `P.{one.__name__}(...)`, a list of them, or a colour, not {given!r}")
    else:
        color = _one_color(f"a {kind}", given)
        given = tuple(replace(s, color=color) for s in (SHADOWS if kind == "shadow" else (Glow(),)))
    if kind == "glow":
        given = tuple(replace(s, size=size) if s.size is None else s for s in given)
    return _specs(kind, None, changes, given, given) if changes and given else (given, given)


def _with_colors(given):
    if isinstance(given, (list, tuple)):
        return type(given)(map(_with_colors, given)) if type(given) in (list, tuple) else given
    return replace(given, color=_paint_color(given.color)) if isinstance(getattr(given, "color", None), str) else given


def _in_proportion(a, b, c):
    a, b = fold(a), fold(b)
    return c if is_expr(a) or is_expr(b) or a == 0 else c * (b / a)


def _turned(a: tuple, b: tuple, c: tuple) -> tuple:
    """The offset that is to `c` as `b` is to `a`: as much longer, and turned as far."""
    if any(is_expr(fold(v)) for v in (*a, *b)) or a == (0, 0):
        return c
    by = complex(*b) / complex(*a)
    return (c[0] * by.real - c[1] * by.imag, c[0] * by.imag + c[1] * by.real)


def _refuse(h, kind: str) -> None:
    from palladion.glyphs.typeset import Typeset

    from .membership import owner_of

    if h.node is None:
        if solid := next((m for m in h.get_family() if m.node is not None and m.node.KIND in _SOLID), None):
            _refuse_solid(h, kind, solid)
        one = len(h._submobjects) == 1
        raise ValueError(f"{h!r} has no picture of its own to {'blur' if kind == 'blur' else 'give a ' + kind}: put its members "
                         f"in a `P.Layer(...)`, which has one, or say it of {f'what it holds, `group[0].set_{kind}(...)`' if one else 'each member'}")
    if h.node.KIND in _SOLID:
        if kind != "glow" or h.node.KIND not in _IN_SPACE:
            _refuse_solid(h, kind, h)
        from palladion.three_d.air import refuse_glow

        return refuse_glow(h)
    if h.node.group_part == fb.Part.Clip:
        _refuse_clip(h, kind)
    _refuse_apart(h, kind)
    if isinstance(owner_of(h), Typeset):
        raise NotImplementedError(f"{h!r} is a part of {owner_of(h)!r}, which is drawn as one: say `set_{kind}` of the whole, or "
                                  f"of a copy of the part laid over it")


_SOFT = "a thin wall that wears a picture which is soft itself, `P.Box(16, .1, 9, color=P.ImagePaint(\"soft.png\"))`"


def _refuse_solid(h, kind: str, solid) -> None:
    """`h`, a solid or a group with `solid` in it."""
    if solid.node.KIND not in _IN_SPACE:
        raise NotImplementedError(f"{h!r}: a {kind} is of what is drawn in 2D")
    if kind == "blur":
        raise NotImplementedError(
            f"{h!r}: solids have no lens yet, so none is drawn out of focus. Paint what lies behind the others soft: {_SOFT}")
    if kind == "glow":
        raise ValueError(f"{h!r} is several things in space, and each glows by itself: `for thing in group: thing.set_glow()`")
    raise NotImplementedError(f"{h!r}: a solid's shadow is thrown by the scene's lamps, unless it says `casts_shadows=False`; "
                              "`set_shadow` is for what is drawn in 2D")


def _refuse_a_card(h, kind: str) -> None:
    raise NotImplementedError(f"{h!r} is a card in the 3D world, which takes no {kind} as one thing yet: give it to what lies on the "
                              f"card, `P.InWorld(P.Layer(shape, {kind}={'.1' if kind == 'blur' else 'True'}))`")


def _refuse_clip(h, kind: str) -> None:
    raise ValueError(f"{h!r} is a clip, which cuts sharply: give the layer the shape as its `mask=`, which may be blurred"
                     if kind == "blur" else f"{h!r} is a clip, which is not drawn: give the {kind} to the layer")


def _refuse_apart(h, kind: str) -> None:
    """What is drawn in pieces has no one picture: an arrow's shaft and tip; for a blur, a shape and what was added to it."""
    if h._owns_members() or not h._submobjects:
        return
    if getattr(h, "has_tip", lambda: False)() or getattr(h, "has_start_tip", lambda: False)() or \
            kind == "blur" and any(m.node is not None for m in h.get_family()[1:]):
        raise NotImplementedError(f"{h!r} is drawn in several pieces, and its {kind} would be of one of them: put it in a layer, "
                                  f"`P.Layer(shape, {kind}={'.1' if kind == 'blur' else 'True'})`")


def cuts(h) -> None:
    """`h` becomes a clip, of which only the outline counts."""
    casts = h.__dict__.get("_casts") or {}
    if casts.get("blur") is not None:
        _refuse_clip(h, "blur")
    for kind in casts:
        h._set_casts(kind, False, {})


class EffectsMixin:
    """What every object says of its shadow, its glow and its blur. In `.animate` each says what it becomes."""

    def _first_effects(self, shadow, glow, blend="normal", brightness=1) -> None:
        """What a constructor is given of them."""
        if blend != "normal":
            self.set_blend(blend)
        if is_expr(fold(brightness)) or brightness != 1:
            self.set_brightness(brightness)
        if shadow is not None and shadow is not False:
            self.set_shadow(shadow)
        if glow is not None and glow is not False:
            self.set_glow(glow)

    def set_shadow(self, shadow=None, *, color=None, opacity=None, blur=None, offset=None, strength=None):
        """Gives it a shadow: `card.set_shadow()`, or a `P.Shadow(...)`, a list of them, a colour; False takes it away.
        `card.set_shadow(strength=2)` or `card.set_shadow(blur=.5, offset=(0, -.45))` changes what is said and leaves the
        rest."""
        said = {"color": color, "opacity": opacity, "blur": blur, "offset": offset, "strength": strength}
        return self._set_casts("shadow", shadow, {k: v for k, v in said.items() if v is not None})

    def set_glow(self, glow=None, *, color=None, size=None, strength=None, white=None):
        """Lets it glow: `lamp.set_glow()`, or a colour, a `P.Glow(...)`; False ends it. `lamp.set_glow(strength=2)`
        changes what is said and leaves the rest."""
        said = {"color": color, "size": size, "strength": strength, "white": white}
        return self._set_casts("glow", glow, {k: v for k, v in said.items() if v is not None})

    def set_blur(self, blur):
        """Draws it out of focus: the standard deviation of the blur, in units of the scene."""
        return self._set_casts("blur", None, {"blur": _number("a blur", blur)})

    def set_motion_blur(self, angle=180):
        """Smears it along its own movement, with all it holds, as a camera's open shutter does, while the rest of the picture stays sharp:
        `scarf.set_motion_blur()`. `angle` says for how much of each frame the shutter is open: 180 degrees, as a film camera's, 360 for all of it;
        0 or None ends it. It is so for the whole film, and nothing is seen of it where the thing stands still. A camera that moves smears
        everything with it. For all that moves there is the run's `--shutter-angle 180`."""
        from .handle import is_view

        if is_view(self) or _IN_CALL and CALL.get() is not None:
            raise NotImplementedError("set_motion_blur is of the whole film: say it before the first play, `x.set_motion_blur()`")
        angle = 0 if angle is None else angle
        if isinstance(angle, bool) or not isinstance(angle, (int, float)) or not 0 <= angle <= 360:
            raise ValueError(f"set_motion_blur: a shutter is open for 0 to 360 degrees of each frame, not {angle!r}")
        if self.node is None:
            for m in self._submobjects:
                m.set_motion_blur(angle)
        elif self.node.KIND in _SOLID:
            raise NotImplementedError(f"{self!r}: motion blur of one thing alone is of what is drawn in 2D. A video with 3D in it has a shutter of its own for all, "
                                      "`--preset master-1080p`; every other picture has it by `--shutter-angle 180`")
        else:
            self.node.smears = angle
        return self

    def get_blur(self):
        said = self.__dict__.get("_said_casts", {}).get("blur")
        return said if said is not None else 0.0


    def set_light(self, *lamps, form=None, palette=None, stuff=None, shade="#463e73", more=0.0, edge=1.0,
                  grain=1.0, brush=1.0, torn=1.0, shadow=0.9, casts=None, share=None, gives=None):
        """Lights it as a painter would: `fox.set_light(lamp, moon)`, the first lamp the one that counts. Its colours in the light
        and in the shade follow from its own colour, the lamps' and `shade`'s, or are said by a `P.Palette(...)`; its form is its
        outline swelled, or a `P.Form(...)`. `stuff="skin"`, "hair", "cloth" or "fur" has them painted as that is; a `P.Face` is
        skin unless you say, and hair where something is laid before it, behind it or `loose`. `edge` is how wide the borders of
        light are, `grain` how rough, `brush` how much they go along brush marks and `torn` how much they end in whole ones, each
        a factor on it. For a drawing of several colours `palette`, `stuff` and `form` may each be one for each colour:
        `stuff={"#c98a5a": "skin", "#efe7d6": "hair"}`. `shadow`, from 0 to 1, is how much of the lamps the parts of a drawing
        take from those drawn before them: a beard from the chest, an arm from the sleeve. Of a figure each limb and the head
        throw one wherever they go, and of a group its members, each as one, but for a single shape that lies on another.
        `casts=[arm, beard]` says by hand which do, and may name what isn't lit with it; on a floor or a wall, `form=P.Ground(...)`, it names
        what throws one there, in its colours as far as that is `clear`. `share` is how much of the light reaches it, 1 unless you say: `mouth.set_light(share=.4)`,
        with no lamp named, says it of what lies in a hollow, before or after all of the figure is lit; its shade gets darker too. `gives` is how much of its light what lies on
        a ground gives back to the room, 1 by itself, and is said so too: `rug.set_light(gives=.3)`. `set_light(None)` ends the light. What `fox.light` holds may be animated:
        `fox.light.more.animate.set_value(.3)`."""
        from palladion.light import gave, lit, reached

        from .handle import _guard_edit, is_view

        if is_view(self) or _IN_CALL and CALL.get() is not None:
            raise NotImplementedError("set_light is said before it is seen: animate the lamp, `lamp.strength`, or `fox.light.more`")
        _guard_edit(self)
        if share is not None or gives is not None:
            if not lamps:
                told = {"form": (form, None), "palette": (palette, None), "stuff": (stuff, None), "shade": (shade, "#463e73"), "more": (more, 0),
                        "edge": (edge, 1), "grain": (grain, 1), "brush": (brush, 1), "torn": (torn, 1), "shadow": (shadow, .9), "casts": (casts, None)}
                if odd := [name for name, (v, usual) in told.items() if v is not usual and (usual is None or v != usual)]:
                    raise ValueError(f"set_light: {odd[0]}= is of a light, so name its lamps too, `set_light(lamp, {odd[0]}=...)`; without "
                                     "them `share=` says how much of the figure's light a part of it takes, and `gives=` how much of its light a surface gives back")
            if share is not None:
                reached(self, share)
            if gives is not None:
                gave(self, gives)
            if not lamps:
                return self
        lamps = tuple(lamp for lamp in lamps if lamp is not None)
        self.__dict__["_light"] = lit(self, lamps, form, palette, shade, more, edge, grain, brush, torn, stuff, shadow, casts)
        return self

    @property
    def light(self):
        """The light `set_light` gave it."""
        light = self.__dict__.get("_light")
        if light is None:
            raise AttributeError(f"{self!r} has no light of its own: `set_light(P.Lamp(...))` gives it one")
        return light

    @property
    def clear(self):
        """How much of a lamp's light comes through it to a ground that it throws its shadow on (`floor.set_light(sun, form=P.Ground(...),
        casts=bottle)`), 0 by itself: `bottle.set(clear=.8)`, or of a part, `lamp["shade"].set(clear=.6)`. So much comes through where nothing but its
        colour takes it, and its shadow has its colours; what isn't clear of the same drawing throws the shadow it has. A number from 0 to 1, or
        something that follows a value; a copy keeps it. It changes that shadow alone, and not how the drawing looks, for which `opacity` is the word."""
        return next((m.node.__dict__["clear"] for m in self.get_family() if m.node is not None and "clear" in m.node.__dict__), 0.0)

    @clear.setter
    def clear(self, much) -> None:
        from .handle import _guard_edit, is_view

        if is_view(self) or _IN_CALL and CALL.get() is not None:
            raise NotImplementedError("clear= is said before it is seen: for one that changes give it a value, `bottle.set(clear=t.value)`, and animate that")
        much = _number("how clear it is", much)
        if not is_expr(much) and much > 1:
            raise ValueError(f"how clear it is goes from 0, not at all, to 1, not {much:g}")
        _guard_edit(self)
        if not (nodes := [m.node for m in self.get_family() if m.node is not None]):
            raise ValueError(f"clear=: {self!r} holds nothing that is drawn")
        for node in nodes:
            node.__dict__["clear"] = much

    def set_edge(self, soft=True, *, grain=0.0, colors=None):
        """Lets its fill end softly at its outline, `soft` units wide, half of it inside: `shade.set_edge(.3)`; by itself, a
        tenth of what it is of. `soft` may be pairs of a place and a number, `[(P.LEFT, 0), (P.DOWN, .3)]`: a direction in the box of the shape, or of the group
        this is said of, or an object, which is followed. `grain`, from 0 to 1, breaks the edge up. `colors` is what the fill
        is multiplied by across it, 0 where the edge begins inside, .5 the outline and 1 its end:
        `{0: P.WHITE, .4: "#d9b48f"}`, each a colour or a pair of it and its opacity. `set_edge(None)` ends it. What
        `shade.edge` holds may be animated: `shade.edge.soft.animate.set_value(.5)`."""
        from palladion.paint.edge import edged

        from .handle import _guard_edit, is_view

        if is_view(self) or _IN_CALL and CALL.get() is not None:
            raise NotImplementedError("set_edge is said before it is seen, `shape.set_edge(0)` for one that gets soft later: animate "
                                      "`shape.edge.soft.animate.set_value(.3)`, or `shape.edge.grain`")
        _guard_edit(self)
        self.__dict__["_edge"] = edged(self, soft, grain, colors)
        return self

    @property
    def edge(self):
        """The edge `set_edge` gave it."""
        edge = self.__dict__.get("_edge")
        if edge is None:
            raise AttributeError(f"{self!r} has no edge of its own: `set_edge(.3)` gives it one")
        return edge

    def _set_casts(self, kind: str, given, changes: dict):
        from .handle import _guard_edit, is_view

        if _IN_CALL and CALL.get() is not None:
            raise NotImplementedError(f"an updater does not set the {kind} of {self!r}: give it an expression or a tracker, "
                                      f"`set_{kind}({'...' if kind == 'blur' else 'blur=t.value' if kind == 'shadow' else 'strength=t.value'})`")
        real = self._real if is_view(self) else self
        _refuse(real, kind)
        if given is not False and real.node.embedding == Node.EMBEDDINGS["planar_in_world"]:
            _refuse_a_card(real, kind)
        if not is_view(self):
            _guard_edit(self)
        ends = say(real, kind, given, changes, later=is_view(self))
        if is_view(self):
            self._cast_ends_at(ends, (kind, given, changes))
        else:
            _put(ends)
        return self


def _own_size(h) -> float:
    from palladion.three_d.air import wide

    return h.__dict__.get("_glows_wide") or wide(h)


def _put(ends: list) -> None:
    for n, prop, v in ends:
        setattr(n, prop, v if len(v) > 1 else v[0])


def restate(h, kind: str, given, changes: dict, of) -> None:
    """Says of `h`, the state of the object `of` at a line of the script, what an animation has left it with."""
    if kind == "time":
        from .own_time import restate

        restate(h, changes, of)
        return
    _put(say(h, kind, given, changes, later=False, whole=True))


def _as_it_stands(h) -> dict:
    """What was said of `h` at the script's line. An object that a play has turned into another casts what that one does: it
    has pictures like those then, which nobody sees before."""
    from .at_line import script

    state = script()
    if state is None or id(h) not in state.redrawn:
        return h.__dict__.get("_said_casts") or {}
    now = state.state(h)
    if more := [like for mine, like in matched(cast_by(h), cast_by(now)) if mine is None]:
        made = [unseen(h, like) for like in more]
        for cast, like in zip(made, more, strict=True):
            for of, nodes, prop, none in parts(cast):
                v = of(like).base(prop)
                v = tuple(0.0 if k == none else x for k, x in enumerate(v if isinstance(v, tuple) else (v,)))
                _put([(n, prop, v) for n in nodes])
        give(h, [*cast_by(h), *made])
        _list(h)
    return now.__dict__.get("_said_casts") or {}


def say(h, kind: str, given, changes: dict, later: bool, whole: bool = False) -> list:
    """Makes the pictures `h` needs, and gives what their nodes hold then, as (node, property, components). `later`: an
    animation says it, so what comes with it is not seen before, and what goes with it stays. `whole`: all it has is said, not
    only what changes."""
    said = _as_it_stands(h) if later else h.__dict__.get("_said_casts") or {}
    casts = h.__dict__.get("_casts") or {}
    out = []
    if kind == "blur":
        value = changes["blur"]
        cast = casts.get("blur")
        if cast is None and not is_expr(value) and value == 0:
            return []
        cast = cast or _made(h.node, "blur")
        out, new, said_now = [(cast.lengths, "value", (value, 0.0))], cast, value
    else:
        now, like_these = said.get(kind, ((), ()))
        solid, space = h.node.KIND == fb.NodeKind.Surface, h.node.KIND in _IN_SPACE
        specs, like_these = _specs(kind, given, changes, now, like_these, (_own_size(h) if solid else _SIZE) if kind == "glow" else None)
        have, new = list(casts.get(kind, ())), []
        # The size that each has: of those that are alike in what can't change, the first was given first.
        sizes = {}
        for k, cast in enumerate(have if kind == "glow" else ()):
            nth = sum(c.fixed == cast.fixed and c.share == cast.share for c in have[:k])
            sizes[id(cast)] = 0.0 if cast.share == _WHITE else next(itertools.islice((s.size for s in now if _fixed(s) == cast.fixed), nth, None), None)
        whole = whole or given is not None or not now or not changes  # else what is not said stays as an animation left it
        white = next((s for s in specs if kind == "glow" and (is_expr(s.white) or s.white)), specs[0] if specs else None)
        for spec in specs:
            wide = (0,) if kind == "shadow" else (1,) if space else (0, 1)
            for share in (*wide, _WHITE) if kind == "glow" and spec is white else wide:  # an object is white once
                like = next((c for c in have if c.fixed == _fixed(spec, share) and c.share == share), None)
                if share == _WHITE and like is None and not is_expr(spec.white) and spec.white == 0:
                    continue
                fresh = like is None
                if fresh:
                    like = _made(h.node, kind, spec, share)
                else:
                    have.remove(like)
                if kind == "glow" and not space:
                    like = enough(like, _draws(spec.strength, share))
                    if not later:
                        like = like._replace(draws=like.draws[:_draws(spec.strength, share)])
                new.append(like)
                out += _values(like, spec, None if fresh or whole else changes)
        for old in have if later else ():  # it fades where it is
            new.append(old)
            if kind == "shadow":
                out.append((old.draws[0], "fill_opacity", (0.0,)))
                continue
            size = sizes[id(old)]
            if size is not None:  # else it went before
                out.append((old.lengths, "value", (size, 0.0)))
        new.sort(key=lambda c: (1, 0, 2)[c.share])  # the wide light first
        said_now, new = (specs, like_these), tuple(new)
    h.__dict__["_casts"] = {**casts, kind: new}
    h.__dict__["_said_casts"] = {**said, kind: said_now}
    _list(h)
    return out

