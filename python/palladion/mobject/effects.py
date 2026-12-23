"""Shadows, glows and blurs: what an object casts (C2; package.fbs SoftPicture).

Each is a blurred picture of what the object's node draws, laid beside it in the same place of the paint order: a path
(`WholePicture`) painted with a `SoftPicture` whose source is the object's own node. The engine makes that picture anew
wherever the object's drawing changes and carries the object's place, presence and opacity into it, so a fade, a move, a
`Create` or a turn needs nothing here. A handle lists these nodes in `_beneath` and `_over`, and `handle._walk` places them
beside its own node, whoever holds it. They are no members, and count in no box.

What an author says of them in numbers is held by the nodes: a colour and an opacity by the path, the rest by a tracker
under it, so each animates like any property. `tie` writes how the picture follows from those numbers:

- A length is the scene's, whatever the object is scaled by, so a blur in the object's own coordinates is divided by its
  scale. (A layer above it does scale it: that is a picture being made larger.)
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

import math
from dataclasses import dataclass, fields, replace
from typing import NamedTuple

from palladion import expr as X
from palladion.core import Group, PaintUse, SoftPicture, Tracker, WholePicture
from palladion.ir import schema_fb as fb
from palladion.theme.colors import ManimColor

from .values import fold, is_expr

_WHOLE = {int(p.pid): name for name in ("opacity", "layer_opacity", "z_index", "paint_rank") for p in [getattr(Group, name)]}
_SOLID = frozenset((fb.NodeKind.Surface, fb.NodeKind.SubdivMesh, fb.NodeKind.VolumeField, fb.NodeKind.PointSplatCloud,
                    fb.NodeKind.ImplicitExpr, fb.NodeKind.Sliced4D, fb.NodeKind.Camera, fb.NodeKind.Light,
                    fb.NodeKind.Tracker))
_LEAST = .02  # of an object's own size: under it a blur gets smaller with it, for a picture has some size
_DRAWS = 8


def _number(what: str, v, least: float | None = 0.0):
    v = fold(v)
    if is_expr(v):
        return v
    if isinstance(v, bool) or not isinstance(v, (int, float)) and not hasattr(v, "__float__"):
        raise TypeError(f"{what} is a number, not {v!r}")
    v = float(v)
    if not math.isfinite(v) or least is not None and v < least:
        raise ValueError(f"{what} is a number{'' if least is None else f' from {least:g}'}, not {v!r}")
    return v


def _one_color(what: str, c):
    from .style import _paint_color

    c = _paint_color(c)
    if not isinstance(c, (ManimColor, tuple)):
        raise NotImplementedError(f"{what} has one colour, not {c!r}")
    return c


@dataclass(frozen=True)
class Shadow:
    """A shadow of what an object draws. `blur` is how soft it is (the Gaussian's standard deviation) and `offset` where it
    falls, both in units of the scene; `inner=True` lets it fall inside the object."""

    color: object = "#000000"
    opacity: object = .75
    blur: object = .22
    offset: tuple = (0.0, -.19)
    inner: bool = False

    def __post_init__(self):
        put = lambda name, v: object.__setattr__(self, name, v)  # noqa: E731
        put("color", _one_color("a shadow", self.color))
        put("opacity", _number("a shadow's opacity", self.opacity))
        put("blur", _number("a shadow's blur", self.blur))
        offset = tuple(self.offset)
        if len(offset) not in (2, 3):
            raise ValueError(f"a shadow's offset is (right, up), not {self.offset!r}")
        put("offset", tuple(_number("a shadow's offset", v, None) for v in offset[:2]))


@dataclass(frozen=True)
class Glow:
    """Light round what an object draws, in its own colours or in `color`. `size` is how far it spreads, in units of the
    scene; `strength` how bright it is; `mix="linear"` spreads bright colours further."""

    color: object = None
    size: object = .148
    strength: object = 1.0
    mix: str = "srgb"

    def __post_init__(self):
        put = lambda name, v: object.__setattr__(self, name, v)  # noqa: E731
        if self.color is not None:
            put("color", _one_color("a glow", self.color))
        put("size", _number("a glow's size", self.size))
        put("strength", _number("a glow's strength", self.strength))
        if not is_expr(self.strength) and self.strength * GLOWS[1][1] > _DRAWS:
            raise ValueError(f"a glow's strength is up to {_DRAWS / GLOWS[1][1]:.1f}, not {self.strength:g}")
        if self.mix not in ("srgb", "linear"):
            raise ValueError(f'a glow mixes in "srgb" or "linear", not {self.mix!r}')


# The owner's choices (2026-12-23). A glow is two pictures: how wide each is, as a share of the glow's size, and how bright.
GLOWS = ((.25, .75 * 2.1), (1.0, 1.15 * 2.1))
# `shadow=True`: a wide one, and a narrow one that holds the object to what it lies on.
SHADOWS = (Shadow(), Shadow(opacity=.55, blur=.044, offset=(0.0, -.037)))


class Cast(NamedTuple):
    """One of an object's pictures: its draws, first the one that holds the paint and the numbers; the tracker of its
    lengths; the tracker of a shadow's offset; its place in GLOWS; and what about it can't change."""

    kind: str
    draws: tuple
    lengths: Tracker
    offset: Tracker | None = None
    share: int = 0
    fixed: tuple = ()


def _pair(v: tuple) -> tuple:
    return tuple(map(fold, v))


def _draws(strength, share: int) -> int:
    v = fold(strength)
    return _DRAWS if is_expr(v) else max(1, min(_DRAWS, math.ceil(v * GLOWS[share][1] - 1e-9)))


def _node(paint, blend) -> WholePicture:
    node = WholePicture(paint, type_name="Cast", fill_rule="nonzero")
    node.stroke_opacity, node.stroke_width, node.fill_opacity, node.blend = 0.0, 0.0, 1.0, blend
    return node


# -- making them -------------------------------------------------------------------------------------------------------
def _made(source, kind: str, spec=None, share: int = 0) -> Cast:
    """A picture of `source` that nobody sees yet, with the numbers `spec` says of it otherwise."""
    lengths = Tracker(label=kind)
    offset = Tracker(label="offset") if kind == "shadow" else None
    fixed = () if spec is None else _fixed(spec)
    tinted = kind == "shadow" or kind == "glow" and spec.color is not None
    paint = SoftPicture(source, tinted=tinted, mix=spec.mix if kind == "glow" else "srgb")
    first = _node(paint, fb.BlendMode.Plus if kind == "glow" else fb.BlendMode.Normal)
    first.add(paint, lengths, *([offset] if offset is not None else ()))
    first.casts = kind
    cast = Cast(kind, (first,), lengths, offset, share, fixed)
    if spec is not None:
        for n, prop, v in _values(cast, replace(spec, **{"opacity" if kind == "shadow" else "strength": 0.0})):
            setattr(n, prop, v if len(v) > 1 else v[0])
    return cast


def _fixed(spec) -> tuple:
    return (spec.inner,) if isinstance(spec, Shadow) else (spec.color is not None, spec.mix)


def _enough(cast: Cast, strength) -> Cast:
    """The cast with as many draws as a glow of that strength takes."""
    first, count = cast.draws[0], _draws(strength, cast.share)
    more = [_node(first.fill_paint.node, fb.BlendMode.Plus) for _ in range(count - len(cast.draws))]
    for n in more:
        n.casts = "glow"
        n.fill_color = first.base("fill_color")
    return cast._replace(draws=(*cast.draws, *more)) if more else cast


def _values(cast: Cast, spec, names=None) -> list:
    """What the nodes of `cast` hold for `spec`, as (node, property, components): for all of it, or for `names` of it."""
    def said(*of) -> bool:
        return names is None or any(n in names for n in of)

    out = []
    if said("color") and spec.color is not None:
        out += [(n, "fill_color", tuple(spec.color)[:3]) for n in cast.draws]
    if cast.kind == "shadow":
        if said("opacity"):
            out.append((cast.draws[0], "fill_opacity", (spec.opacity,)))
        if said("blur"):
            out.append((cast.lengths, "value", (spec.blur, 0.0)))
        if said("offset"):
            out.append((cast.offset, "value", tuple(spec.offset)))
    elif said("size", "strength"):
        out.append((cast.lengths, "value", (spec.size, spec.strength)))
    return out


# -- how they follow from the numbers --------------------------------------------------------------------------------------
def tie(h) -> None:
    """Writes how the pictures of `h` follow from its numbers and from where it stands now."""
    casts = h.__dict__.get("_casts")
    if not casts or h.node is None:
        return
    src, blur = h.node, casts.get("blur")
    size = [X.maximum(abs(src.read("scale", k)), _LEAST) for k in (0, 1)]
    away = None
    for cast in _all(casts):
        first, own = cast.draws[0], cast.lengths.read("value", 0)
        if cast.kind == "glow":
            own = own * GLOWS[cast.share][0]
            for k, n in enumerate(cast.draws):
                n.fill_opacity = X.minimum(X.maximum(cast.lengths.read("value", 1) * GLOWS[cast.share][1] - float(k), 0.0), 1.0)
        if blur is not None and cast is not blur:  # of what is seen, which is blurred already
            own = X.sqrt(own * own + blur.lengths.read("value", 0) * blur.lengths.read("value", 0))
        first.fill_paint.node.blur_sigma = tuple(own / s for s in size)
        if cast.offset is not None:
            away = _above(src) if away is None else away
            x, y = _into(away, cast.offset.read("value", 0), cast.offset.read("value", 1))
            length = X.maximum(X.sqrt(x * x + y * y), 1e-4)
            first.angle, first.scale = X.arctan2(y, x), (length, length, 1.0)
            if first.fill_paint.place is None:
                first.fill_paint = PaintUse(first.fill_paint.node, (1.0, 0.0, 0.0, 1.0, 1.0, 0.0), "user")


def gather(root) -> None:
    """Puts each object under `root` that casts something, and what it casts, in a group that fades as one, as the last
    thing before the package is written."""
    from palladion.expr import Op

    from palladion.timeline.view import _replace_reads

    lifted, stack = {}, [root]
    while stack:
        up = stack.pop()
        stack.extend(up.children)
        at = {id(c): c for c in up.children}
        cast: dict[int, list] = {}  # by the node it is of
        for c in up.children:
            if isinstance(c, WholePicture) and c.fill_paint is not None and isinstance(c.fill_paint.node, SoftPicture):
                src = c.fill_paint.node.source
                if id(src) in at and src.group_part in (fb.Part.Content, fb.Part.Mask):
                    cast.setdefault(id(src), []).append(c)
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
            group = _together(c, up, [n for n in up.children if n is c or any(n is x for x in cast[id(c)])])
            lifted[id(c)] = group
            out.append(group)
        up.children[:] = out
    if not lifted:
        return

    def leaf(e):
        if e.op == Op.Read and e.owner.channel == "property" and e.owner.property in _WHOLE and \
                (group := lifted.get(id(e.owner.node))) is not None:
            return group.read(_WHOLE[e.owner.property], e.owner.component, captured=e.owner.captured)
        return None

    _replace_reads(root, leaf)


def _together(src, up, nodes: list) -> Group:
    group = Group(type_name="Whole")
    group.site, group.isolate, group.layout_item = src.site, True, src.layout_item
    group.group_part, group.blend = src.group_part, src.blend
    blurred = any(getattr(n, "casts", None) == "blur" for n in nodes)
    src.group_part, src.blend, src.layout_item = fb.Part.Source if blurred else fb.Part.Content, fb.BlendMode.Normal, None
    for pid, name in _WHOLE.items():
        if pid in src._props:
            group._props[pid] = src._props.pop(pid)
        for n in nodes:
            n._props.pop(pid, None)
            for clip in n.clips(name):
                n.drop_clip(clip)
                if n is src:
                    group._clips.append(clip)
    for n in nodes:
        n.parent = group
    group.children[:], group.parent = nodes, up
    return group


def _above(node) -> tuple | None:
    """The turn and size of what `node` is drawn in, as (a, b, c, d) in columns; None where that is the scene."""
    from .membership import _is_root

    up = node.parent
    if up is None or _is_root(up):
        return None
    top = up
    while top.parent is not None and not _is_root(top.parent):
        top = top.parent
    c, s = X.cos(top.read("angle")), X.sin(top.read("angle"))
    w, h = top.read("scale", 0), top.read("scale", 1)
    own = (c * w, s * w, -s * h, c * h)
    if up is top:
        return own
    a, b, d, e = (up.read_world(k, frame=top) for k in (0, 1, 4, 5))
    return (own[0] * a + own[2] * b, own[1] * a + own[3] * b, own[0] * d + own[2] * e, own[1] * d + own[3] * e)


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
    mine = {id(n) for n in h.__dict__.get("_cast_nodes", ())}
    beneath = [n for n in h.__dict__.get("_beneath", ()) if id(n) not in mine]
    over = [n for n in h.__dict__.get("_over", ()) if id(n) not in mine]
    under = [n for c in _all(casts) for n in c.draws]
    h.__dict__["_beneath"], h.__dict__["_over"], h.__dict__["_cast_nodes"] = [*under, *beneath], over, under
    kept = {id(n) for n in under}
    up = h.node.parent
    for n in [n for n in (up.children if up is not None else ()) if id(n) in mine - kept]:
        up.children.remove(n)
        n.parent = None
    with settling():
        for p in [ref() for ref in h._parents.values()]:
            if p is not None:
                follow(p)


# -- what an author says of them ---------------------------------------------------------------------------------------------
def _specs(kind: str, given, changes: dict, now: tuple) -> tuple:
    """What an object has once an author says `given` and `changes` of it, which has `now`."""
    one = Shadow if kind == "shadow" else Glow
    if given is None and changes and now:
        first, rest = now[0], []
        new = replace(first, **changes)
        for s in now[1:]:  # each in the proportion it has to the first
            more = {}
            for name, v in changes.items():
                a, b, c = getattr(first, name), getattr(s, name), getattr(new, name)
                more[name] = c if name in ("color", "mix", "inner") else tuple(map(_in_proportion, a, b, c)) \
                    if name == "offset" else _in_proportion(a, b, c)
            rest.append(replace(s, **more))
        return (new, *rest)
    if given is None and not changes or given is True:
        given = SHADOWS if kind == "shadow" else (Glow(),)
    elif given is None:
        given = (one(),)
    elif given is False:
        given = ()
    elif isinstance(given, one):
        given = (given,)
    elif isinstance(given, (list, tuple)) and all(isinstance(s, one) for s in given):
        given = tuple(given)
    elif isinstance(given, (Shadow, Glow, list)) or isinstance(given, (int, float)):
        raise TypeError(f"{kind} is True, a `P.{one.__name__}(...)`, a list of them, or a colour, not {given!r}")
    else:
        color = _one_color(f"a {kind}", given)
        given = tuple(replace(s, color=color) for s in (SHADOWS if kind == "shadow" else (Glow(),)))
    return _specs(kind, None, changes, given) if changes and given else given


def _in_proportion(a, b, c):
    a, b = fold(a), fold(b)
    if not is_expr(a) and a == 0:
        return b if not is_expr(b) and b != 0 else c
    return c * (b / a)


def _refuse(h, kind: str) -> None:
    from palladion.glyphs.typeset import Typeset

    from .membership import owner_of

    if h.node is None:
        raise ValueError(f"{h!r} has no picture of its own to {'blur' if kind == 'blur' else 'give a ' + kind}: put its members "
                         f"in a `P.Layer(...)`, which has one, or say it of each member")
    if h.node.KIND in _SOLID:
        raise NotImplementedError(f"{h!r}: a {kind} is of what is drawn in 2D")
    if kind == "blur" and h.node.group_part == fb.Part.Clip:
        raise ValueError(f"{h!r} is a clip, which cuts sharply: give the layer the shape as its `mask=`, which may be blurred")
    if isinstance(owner_of(h), Typeset):
        raise NotImplementedError(f"{h!r} is a part of {owner_of(h)!r}, which is drawn as one: say `set_{kind}` of the whole, or "
                                  f"of a copy of the part laid over it")


class EffectsMixin:
    """What every object says of its shadow, its glow and its blur. In `.animate` each says what it becomes."""

    def set_shadow(self, shadow=None, *, color=None, opacity=None, blur=None, offset=None):
        """Gives it a shadow: `card.set_shadow()`, or a `P.Shadow(...)`, a list of them, a colour; False takes it away.
        `card.set_shadow(blur=.5, offset=(0, -.45))` changes what is said and leaves the rest. The shadow of `shadow=True`
        is a wide one and a narrow one, which changes in proportion."""
        said = {"color": color, "opacity": opacity, "blur": blur, "offset": offset}
        return self._set_casts("shadow", shadow, {k: v for k, v in said.items() if v is not None})

    def set_glow(self, glow=None, *, color=None, size=None, strength=None):
        """Lets it glow: `lamp.set_glow()`, or a colour, a `P.Glow(...)`; False ends it. `lamp.set_glow(strength=2)`
        changes what is said and leaves the rest."""
        said = {"color": color, "size": size, "strength": strength}
        return self._set_casts("glow", glow, {k: v for k, v in said.items() if v is not None})

    def set_blur(self, blur):
        """Draws it out of focus: the standard deviation of the blur, in units of the scene."""
        return self._set_casts("blur", None, {"blur": _number("a blur", blur)})

    def get_blur(self):
        said = self.__dict__.get("_said_casts", {}).get("blur")
        return said if said is not None else 0.0

    def _set_casts(self, kind: str, given, changes: dict):
        from . import stepping
        from .handle import _guard_edit, is_view

        if stepping.CALL.get() is not None:
            raise NotImplementedError(f"an updater does not set the {kind} of {self!r}: give it an expression or a tracker, "
                                      f"`set_{kind}({'...' if kind == 'blur' else 'blur=t.value' if kind == 'shadow' else 'strength=t.value'})`")
        real = self._real if is_view(self) else self
        _refuse(real, kind)
        if not is_view(self):
            _guard_edit(self)
        for n, prop, v in say(real, kind, given, changes, later=is_view(self)):
            if is_view(self):
                self._casts_to(n, prop, v)
            else:
                setattr(n, prop, v if len(v) > 1 else v[0])
        return self


def say(h, kind: str, given, changes: dict, later: bool) -> list:
    """Makes the pictures `h` needs, and gives what their nodes hold then, as (node, property, components). `later`: an
    animation says it, so what comes with it is not seen before, and what goes with it stays."""
    casts = h.__dict__.get("_casts") or {}
    said = h.__dict__.get("_said_casts") or {}
    out = []
    if kind == "blur":
        value = changes["blur"]
        cast = casts.get("blur")
        if cast is None and not is_expr(value) and value == 0:
            return []
        cast = cast or _made(h.node, "blur")
        out, new, said_now = [(cast.lengths, "value", (value, 0.0))], cast, value
    else:
        now = said.get(kind, ())
        specs = _specs(kind, given, changes, now)
        have, new = list(casts.get(kind, ())), []
        per = (0,) if kind == "shadow" else (0, 1)
        whole = given is not None or not now or not changes  # else what is not said stays as an animation left it
        for spec in specs:
            for share in per:
                like = next((c for c in have if c.fixed == _fixed(spec) and c.share == share), None)
                fresh = like is None
                if fresh:
                    like = _made(h.node, kind, spec, share)
                else:
                    have.remove(like)
                if kind == "glow":
                    like = _enough(like, spec.strength)
                    if not later:
                        like = like._replace(draws=like.draws[:_draws(spec.strength, share)])
                new.append(like)
                out += _values(like, spec, None if fresh or whole else changes)
        for old in have if later else ():  # it fades where it is
            new.append(old)
            out += [(old.draws[0], "fill_opacity", (0.0,))] if kind == "shadow" else [(old.lengths, "value", (old.lengths.base("value")[0], 0.0))]
        new.sort(key=lambda c: c.share == 0 and kind == "glow")  # the wide light first
        said_now, new = specs, tuple(new)
    h.__dict__["_casts"] = {**casts, kind: new}
    h.__dict__["_said_casts"] = {**said, kind: said_now}
    _list(h)
    return out

