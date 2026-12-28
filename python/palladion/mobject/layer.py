"""`Layer`: a group drawn as one picture (C2; package.fbs Node.isolate, part, mask_kind, LayerOpacity).

A layer is a rigid owner: its node is a core group that holds a place, a turn, a size and an opacity of its own, and its
members' nodes are that group's children, drawn in its coordinates. Its picture is faded, cut, masked and blended as one.
What joins it stays where it was drawn, and so does what leaves it, as in Manim, whose points are absolute: what a script
says of a part is in the scene's coordinates, whatever layer the part is in.

A clip and a mask are objects of their own beside the members: they are drawn in the layer's coordinates and move with
it, but are none of its `submobjects`, count in no box, and what paints the layer does not reach them.
"""

from __future__ import annotations

import functools
import weakref

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.ir import schema_fb as fb

from . import effects, inside
from . import stepping as _stepping
from .along import maker_of
from .animate import FLOWS
from .handle import Mobject
from .membership import _PROBE, _affine, last_held, owner_of
from .own_time import OwnTimeMixin, held, seen
from .owner import LayoutOwner, Owner
from .stepping import CALL
from .frame import Turned, add, mul
from .values import fold, is_expr

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
_MASK_BY = {"alpha": fb.MaskKind.Alpha, "luminance": fb.MaskKind.Luminance}


class Layer(OwnTimeMixin, Owner):
    """A group drawn as one picture. `P.Layer(card, words, opacity=.4)` fades it whole, without its parts showing through
    one another. `clip=shape` shows it only inside a shape, `mask=anything` by how much the mask covers (`mask_by="alpha"`)
    or by how light it is (`"luminance"`), `blend=` lays the picture on what is below. `layer.clip` and `layer.mask` are
    those objects, to animate like any other. `layer.set_opacity` and `layer.get_opacity` are the picture's own opacity;
    each part keeps its own.

    An object is in one layer. The layer has a place, a turn and a size of its own, so what moves it carries its parts.

    What it holds may keep time of its own: `delay=.4` is later, `speed=.5` half as fast, `loop=1.2` comes round every 1.2 s,
    `drawings=12` holds a round to twelve pictures, `time=lambda t: ...` is any formula in their place. `frames_held=2` holds
    every drawing for two frames, where the layer stands too: on twos. Each also by `layer.set(speed=.5)`."""

    KEEPS_MEMBERS_PLACED = True
    _VECTOR = True  # it goes wherever a drawing does, into a `VGroup` too

    def __init__(self, *mobjects, opacity=1, clip=None, mask=None, mask_by: str = "alpha", blur=0,
                 blend: str = "normal", brightness=1, shadow=None, glow=None, delay=None, speed=None, loop=None, drawings=None,
                 time=None, frames_held=None, z_index: float = 0, key: str | None = None):
        if mask_by not in _MASK_BY:
            raise ValueError(f"mask_by is one of {', '.join(map(repr, _MASK_BY))}, not {mask_by!r}")
        self._clip = self._mask = None
        node = self._made(key)
        node.mask_kind = _MASK_BY[mask_by]
        super().__init__(node, *_listed(mobjects))
        if clip is not None:
            self.set_clip(clip)
        if mask is not None:
            self.set_mask(mask)
        if z_index:
            self.z_index = z_index
        if is_expr(fold(opacity)) or opacity != 1:
            self.set_opacity(opacity)
        if is_expr(fold(blur)) or blur != 0:
            self.set_blur(blur)
        self._first_effects(shadow, glow, blend, brightness)
        words = {"delay": delay, "speed": speed, "loop": loop, "drawings": drawings, "time": time, "frames_held": frames_held}
        if any(v is not None for v in words.values()):
            self.set(**{w: v for w, v in words.items() if v is not None})

    @classmethod
    def _of(cls, node) -> Layer:
        """A layer whose node is `node`, a group that says itself whether it isolates (an imported one)."""
        layer = object.__new__(Layer)
        layer._clip = layer._mask = None
        Owner.__init__(layer, node)
        layer._scale_strokes()
        return layer

    def _scale_strokes(self) -> None:
        """The lines in it get wider and thinner with it, as a drawing's do. (An author's own layer keeps the widths they
        gave, as everything of Manim's does when it is scaled.)"""
        self._strokes_scale = True
        self.node.stroke_scale = X.sqrt(abs(self.node.read("scale", 0) * self.node.read("scale", 1)))

    def _fill(self, parts: list, clip, mask) -> None:
        """What the import finds in the layer, its nodes saying already which is the clip and which the mask."""
        self._clip, self._mask = clip, mask
        for p in self._parts():
            p._parents[id(self)] = weakref.ref(self)
        self._filling = True  # they are in its coordinates already
        try:
            self.add(*parts)
        finally:
            del self._filling

    def _made(self, key) -> GroupNode:
        node = GroupNode(key=key, type_name="Layer")
        node.isolate = True
        return node

    def add(self, *mobjects):
        for h in _listed(mobjects):
            if isinstance(h, Mobject) and not self._boxed(h):
                raise ValueError(f"{h!r} is the {'clip' if h is self._clip else 'mask'} of {self!r}: add a copy of it, which is "
                                 "drawn")
        return super().add(*mobjects)

    # -- its clip and its mask -----------------------------------------------------------
    @property
    def clip(self):
        """The shape inside which the layer shows, or None: `iris.clip.animate.scale(20)` opens it."""
        return self._clip

    @property
    def mask(self):
        """What the layer shows through, or None."""
        return self._mask

    def set_clip(self, shape) -> Layer:
        """Shows the layer only inside `shape`, a filled shape of one path, whatever its colours; None ends that."""
        if shape is not None:
            if not isinstance(shape, Mobject) or shape.node is None or shape.node.KIND != fb.NodeKind.Path2D or shape._submobjects:
                raise TypeError(f"a layer is clipped by one shape, not {shape!r}: join several into one with `P.Union`, or "
                                "give them as `mask=`")
        return self._set_part("_clip", shape, fb.Part.Clip)

    def set_mask(self, mask, by: str | None = None) -> Layer:
        """Shows the layer by how much `mask` covers, or by how light it is (`by="luminance"`); None ends that."""
        self._edited("its mask")
        if by is not None:
            if by not in _MASK_BY:
                raise ValueError(f"by is one of {', '.join(map(repr, _MASK_BY))}, not {by!r}")
            self.node.mask_kind = _MASK_BY[by]
        if mask is not None and not isinstance(mask, Mobject):
            raise TypeError(f"a mask is an object, not {type(mask).__name__}")
        if mask is not None and mask.node is None:
            mask = Layer(mask)  # one node to show or hide, for a collection
        return self._set_part("_mask", mask, fb.Part.Mask)

    def _set_part(self, name: str, new, part) -> Layer:
        self._edited("its clip" if name == "_clip" else "its mask")
        old = getattr(self, name)
        if new is old:
            return self
        if new is not None and (new.node.group_part != fb.Part.Content or owner_of(new) is not None):
            raise ValueError(f"{new!r} is in {owner_of(new)!r} already: give this layer a copy of it, `{'clip' if part == fb.Part.Clip else 'mask'}=shape.copy()`")
        if part == fb.Part.Clip and new is not None:
            effects.cuts(new)
        setattr(self, name, new)
        if new is not None:
            new.node.group_part = part
            new._parents[id(self)] = weakref.ref(self)
        try:
            self._members_changed()
        except BaseException:
            setattr(self, name, old)
            if new is not None:
                new.node.group_part = fb.Part.Content
                new._parents.pop(id(self), None)
            raise
        if old is not None:
            old.node.group_part = fb.Part.Content
            old._parents.pop(id(self), None)
        for h in new.get_family() if FLOWS[0] and new is not None and part == fb.Part.Mask else ():
            if h.node is not None and (course := h.node.__dict__.get("course")) is not None:
                course.masks(self.node)
        return self

    def _edited(self, what: str) -> None:
        from .at_line import FilmHolds
        from .handle import _guard_edit, is_view

        if is_view(self) or _IN_CALL and CALL.get() is not None:
            raise FilmHolds(f"{self!r}: {what} does not change to another object during the scene: animate the one "
                                      "it has, `layer.clip.animate` or `layer.mask.animate`, or lay two layers and fade "
                                      "from one to the other")
        _guard_edit(self)

    def _parts(self) -> list:
        return [p for p in (self.__dict__.get("_clip"), self.__dict__.get("_mask")) if p is not None]

    def _placed_members(self) -> list:
        clip, mask = self.__dict__.get("_clip"), self.__dict__.get("_mask")
        return [*([clip] if clip is not None else ()), *self._submobjects, *([mask] if mask is not None else ())]

    def _boxed(self, member) -> bool:
        return super()._boxed(member) and not any(member is p for p in self._parts())

    def _member_groups(self, member, groups: list) -> list:
        if "_own_time" not in self.__dict__:
            return super()._member_groups(member, groups)
        return held(self, super()._member_groups(member, seen(self, member, groups) if self._boxed(member) else groups))

    def _member_edits(self, member, edits: list, own: list) -> list:
        if "_own_time" not in self.__dict__:
            return edits + own
        return held(self, (seen(self, member, edits) if self._boxed(member) else edits) + own)

    def _copied(self) -> None:
        super()._copied()
        if self.__dict__.get("_strokes_scale"):
            self._scale_strokes()  # by the copy's own size
        for p in self._parts():
            p._parents[id(self)] = weakref.ref(self)

    # -- its parts by name ---------------------------------------------------------------
    def __getitem__(self, name):
        """`fox["arm"]`, the part of that id, else of that name; a number counts parts, as on any group."""
        if not isinstance(name, str):
            return super().__getitem__(name)
        from .names import named

        return named(self, name)

    def select(self, css: str | None = None, *, inside=None):
        """A group of the parts a selector fits: `fox.select(".fur")`, `"#arm path"`, `"g.leg > path"`, `"circle, ellipse"`.
        `inside=` a shape, or several, takes of those the ones that lie in it for more than half; without a selector, of all
        its shapes: `fox.select(inside=P.Circle(1).move_to(fox["eye"]))`."""
        from .names import selected

        return selected(self, css, inside)

    def parts(self):
        """The tree of its parts, to print: what each is, its id, name and classes, its size."""
        from .names import Parts

        return Parts(self)

    # -- its own opacity -----------------------------------------------------------------
    _FADES_WHOLE = True

    def set_opacity(self, opacity, family: bool = True) -> Layer:
        """The opacity of the layer's picture, whole; its parts keep theirs. `layer.set_fill(opacity=...)` sets the parts'."""
        self._set_number("layer_opacity", opacity)
        return self

    def get_opacity(self):
        """The opacity of the layer's picture (`set_opacity`), not its parts'."""
        return self._get_number("layer_opacity")

    def fade(self, darkness: float = .5, family: bool = True) -> Layer:
        return self.set_opacity((1. - darkness) * self.get_opacity())

    # -- what goes by another part of it ---------------------------------------------------
    def _hold_inside(self, moves: bool = False) -> None:
        """Before it moves: what goes by another part of it does so in it (`inside`)."""
        from .at_line import script

        if self.node.children and "_real" not in self.__dict__ and (left := inside.say(self)) and moves and script() is None:
            whose = {id(m.node): m for m in self.get_family()}
            n, part = (repr(whose[id(x)]) if id(x) in whose else type(x).__name__ for x in left[0][:2])
            raise NotImplementedError(
                f"{self!r} is moved, in which {n} goes by the box of {part}, another part of it, and that was said while the layer was "
                f"turned: a box lies along the scene's axes, so it cannot go with the layer. Say what {n} goes by before the layer is turned")

    def _frame_edit(self, L, about, v) -> None:
        self._hold_inside(True)
        super()._frame_edit(L, about, v)

    # -- what comes and goes -------------------------------------------------------------
    def _members_moving(self, entering: list, leaving: list):
        if "_filling" in self.__dict__:
            return None
        for h, dst in leaving:
            inside.unsay(self, [h.node], None if dst is None else dst.node)
        from palladion.glyphs.typeset import _apply, _converted, _snapshot, _undo

        def undo() -> None:
            _undo(saved)
            for node, width in reversed(widths):
                node.stroke_width = width

        moves = [(h, src, self) for h, src in entering if not getattr(src, "KEEPS_MEMBERS_PLACED", False)]
        moves += [(h, self, dst) for h, dst in leaving if not isinstance(dst, LayoutOwner)]
        edits = [(h, map_, fold(line_scale(src) / line_scale(dst))) for h, src, dst in moves
                 if (map_ := self._between(h, src, dst)) is not None]
        saved, widths = [], []
        try:
            for h, (L, t), wider in edits:
                widths += widen(h, wider, [L])
                for c in _converted(h):
                    saved.append(_snapshot(c))
                    _apply(c, L, t)
        except BaseException:
            undo()
            raise
        return undo

    def _between(self, h, src, dst):
        """The map that keeps `h` where it is drawn as it goes from `src` to `dst`; None where the two agree, and for what
        stands where something else puts it (`PLACES_ITSELF`: a rig's joints, and what holds a part of it)."""
        if getattr(type(h), "PLACES_ITSELF", False) or maker_of(h.node) is not None:  # or that goes along with another thing
            return None
        sides = []
        for o in (src, dst):
            above, stops = o, False
            while above is not None and not stops:
                stops = isinstance(above, LayoutOwner)
                above = owner_of(above)
            if stops:
                raise ValueError(f"{h!r} cannot be kept where it is drawn as it {'joins' if dst is self else 'leaves'} "
                                 f"{self!r}, which a layout places at build: change what the layer holds before it goes "
                                 "into the layout")
            sides.append((np.identity(3), [0., 0., 0.]) if o is None else _down(o, h))
        (S, s), (D, d) = sides
        if all(a is b or not is_expr(a) and not is_expr(b) and a == b for a, b in zip([*S.flat, *s], [*D.flat, *d])):
            return None
        off = [add(a, -b) for a, b in zip(s, d, strict=True)]
        if S.dtype == object or D.dtype == object or any(is_expr(fold(v)) for v in off):
            S, D, off = self._as_it_goes(h, dst, (S, s), (D, d))
        size = np.linalg.svd(D, compute_uv=False)
        if not size[0] > 0 or size[-1] <= 1e-12 * size[0]:
            raise ValueError(f"{h!r} cannot join {dst!r}, which has no size: nothing maps into it")
        Di = np.linalg.inv(D)
        if any(is_expr(v) for v in off):
            return Di @ S, [functools.reduce(add, (mul(float(k), v) for k, v in zip(row, off))) for row in Di]
        return Di @ S, Di @ np.array(off, float)

    def _as_it_goes(self, h, dst, src_side: tuple, dst_side: tuple) -> tuple:
        """Asked for a member that comes or goes while what holds it goes by a value: the two sides' linear parts in numbers, and how far
        the one lies from the other. A layer has no answer."""
        raise ValueError(f"{h!r} cannot be kept where it is drawn as it {'joins' if dst is self else 'leaves'} {self!r}, "
                         "whose place, turn or size follows a value: change what the layer holds before it follows one")


def line_scale(owner):
    """How much wider lines are drawn in `owner` than they say: a number, or what follows its size."""
    out = 1.0
    while owner is not None:
        if getattr(owner, "_strokes_scale", False):
            x, y = (fold(v) for v in owner.node.base("scale")[:2])
            out = mul(out, X.sqrt(abs(x * y)) if is_expr(x) or is_expr(y) else abs(x * y) ** .5 or 1.0)
        owner = owner_of(owner)
    return out


def _sizes(L):
    """How much larger a linear map draws what lies in the picture."""
    if isinstance(L, Turned):
        return 1.0
    if L.dtype != object:
        return abs(np.linalg.det(L[:2, :2])) ** .5
    return fold(X.sqrt(abs(add(mul(L[0, 0], L[1, 1]), mul(-1.0, mul(L[0, 1], L[1, 0]))))))


def widen(h, wider, maps: list) -> list:
    """Keeps the lines of `h` as wide as they are drawn, where it goes from one group to another in which lines are drawn
    `wider` times narrower and the linear `maps`, one after another, size it. Gives what it changed, as (node, the width
    before)."""
    out, size = [], 1.0
    for L in maps:
        size = mul(size, _sizes(L))
    stack = [(h, wider, is_expr(size) or size > 0)]
    while stack:
        m, w, sized = stack.pop()
        if sized and getattr(m, "_strokes_scale", False):
            w = fold(w / size)  # the maps size its lines with it
        if not is_expr(w) and abs(w - 1) < 1e-9:
            continue
        if m.node is not None and hasattr(type(m.node), "stroke_width"):
            out.append((m.node, m.node.base("stroke_width")))
            m.node.stroke_width = out[-1][1] * w
        sized = sized and not (m.node is not None and m._owns_members())
        stack += [(c, w, sized) for c in (m._placed_members() if m._owns_members() else m._submobjects)]
    return out


def _down(owner, member) -> tuple:
    """`(A, b)`: `x = A y + b` from the coordinates `owner` draws `member` in to the scene's."""
    groups, h = owner._member_groups(member, [(_PROBE.copy(), (None, None, None))]), owner
    while (o := owner_of(h)) is not None:
        groups, h = o._member_groups(h, groups), o
    (a, off), = groups
    return _affine(a, off)


def _listed(mobjects) -> list:
    """The members a call gives: objects, and lists of them."""
    out = []
    for m in mobjects:
        out += _listed(m) if isinstance(m, (list, tuple)) else [m]
    return out


__all__ = ["Layer"]
