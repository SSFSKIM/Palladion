"""Manim's creation animations (C3 V5): `Create`, `Uncreate`, `DrawBorderThenFill`,
`Write`, `Unwrite`, `SpiralIn`, `ShowIncreasingSubsets`, `ShowSubmobjectsOneByOne`.

Ported from `manim/animation/creation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim replaces each drawn member's points, every
frame, by the part of them between two proportions of its curves
(`pointwise_become_partial`); here that part is the member's visible range (the engine's
trim, AD8), a function of progress, asked of the member (`reveal.py`). Where Manim also
sets a member's style (the outline of `DrawBorderThenFill`, the opacity of the reveals by
count) the style is written on the nodes that draw the member's paint
(`Mobject._paint_nodes`), each from its own value when the animation starts; where it
moves a member (`SpiralIn`) the move is the member's nodes' translation, from reads of the
state when the animation starts (AD7).

The drawn members are asked for at the hand-over (`_prepare`), never at the author's
line, and so are the defaults `Write` computes from their number.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.mobject.style import STROKE_WIDTH_UNIT, _paint_color
from palladion.rate import double_smooth, linear, smooth
from palladion.theme import constants as C
from palladion.timeline.animation import Change, _handles_only

from ._base import ManimAnimation
from .reveal import drawn_members, refuse_typeset_items, reveal


class _Prepared(ManimAnimation):
    """An animation whose changes are built from its subjects' members, asked at the
    hand-over (`_prepare`, V3's `Item._prepare`): `_build()` returns them."""

    def _build(self) -> list[Change]:
        raise NotImplementedError

    def _prepare(self) -> None:
        self._prepared = self._build()

    def changes(self) -> list[Change]:
        if "_prepared" not in self.__dict__:  # a kernel that does not ask `_prepare` yet
            self._prepare()
            return self.__dict__.pop("_prepared")
        return list(self._prepared)


class ShowPartial(ManimAnimation):
    """The base of the reveals: of each drawn member (the subject's family members with
    points, in Manim's order) the part `_bounds(a)` shows at the member's own progress
    `a`, which is the animation's under its rate function and lag (`alpha`).

    The members are asked at the hand-over (`_prepare`), where an equation declares its
    glyphs: a reveal of an equation is always per glyph, each with its own range under
    the lag, as Manim's is."""

    def _bounds(self, a) -> tuple:
        """`(start, end)` proportions at member progress `a`; None for an end that stays."""
        raise NotImplementedError

    def _prepare(self) -> None:
        members = drawn_members(self.mobjects[0])
        n = len(members)
        lo, hi = self._bounds(0.0)
        self._revealed = []
        for i, m in enumerate(members):
            self._revealed.extend(reveal(
                m, None if lo is None else (lambda p, i=i: self._bounds(self.alpha(p, i, n))[0]),
                None if hi is None else (lambda p, i=i: self._bounds(self.alpha(p, i, n))[1])))

    def changes(self) -> list[Change]:
        if "_revealed" not in self.__dict__:  # a kernel that does not ask `_prepare` yet
            self._prepare()
            return self.__dict__.pop("_revealed")
        return list(self._revealed)


class Create(ShowPartial):
    """Draws `mobject` from the start of each of its paths to the end, one member after
    another (`lag_ratio` 1), and puts it on screen."""

    def __init__(self, mobject, lag_ratio: float = 1.0, introducer: bool = True, *, run_time=1.0, rate_func=smooth,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool = True, key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)

    def _bounds(self, a) -> tuple:
        return (None, a)


class Uncreate(Create):
    """`Create` run backwards: each member is undrawn from its end to its start, the
    first member first (the rate function reversed per member, Manim's
    `reverse_rate_function`), and the subject is taken off screen at the end.

    As in Manim, what is left is the empty range: an object introduced again afterwards
    shows nothing until it is drawn again."""

    def __init__(self, mobject, reverse_rate_function: bool = True, remover: bool = True, *, lag_ratio: float = 1.0,
                 run_time=1.0, rate_func=smooth, name: str | None = None, suspend_mobject_updating: bool = True,
                 key: str | None = None):
        super().__init__(mobject, lag_ratio=lag_ratio, introducer=False, run_time=run_time, rate_func=rate_func,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, key=key)


# -- stroke, then fill --------------------------------------------------------------------


def _halves(a):
    """Manim's `integer_interpolate(0, 2, a)` as `(second half, residue)`: the half of a
    member's progress `a` it is in, and the progress within it (0 at or below 0, 1 at or
    above 1)."""
    second = a >= 0.5
    residue = X.where(a >= 1, 1.0, X.where(a <= 0, 0.0, X.where(second, 2 * a - 1, 2 * a)))
    return second, residue


def _lerp(start, end, t):
    """Manim's `interpolate`: `(1 - t) · start + t · end`."""
    return (1 - t) * start + t * end


class DrawBorderThenFill(_Prepared):
    """Draws each member's outline (its own stroke colour, or `stroke_color`, at
    `stroke_width`, no fill) in the first half of the member's progress, then takes its
    style from the outline's to its own in the second (Manim's `interpolate_submobject`):
    the outline is the member's visible range, then its paint."""

    def __init__(self, vmobject, run_time=2, rate_func=double_smooth, stroke_width: float = 2, stroke_color=None,
                 introducer: bool = True, *, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool = True,
                 key: str | None = None):
        super().__init__(vmobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.stroke_width, self.stroke_color = stroke_width, stroke_color

    def _members(self) -> list:
        """The drawn members, in the order the lag takes them."""
        return drawn_members(self.mobjects[0])

    def _build(self) -> list[Change]:
        members = self._members()
        n = len(members)
        out: list[Change] = []
        for i, m in enumerate(members):
            def a(p, i=i):
                return self.alpha(p, i, n)

            def end(p, a=a):  # the outline drawn in the first half, whole in the second
                second, residue = _halves(a(p))
                return X.where(second, 1.0, residue)

            out.extend(reveal(m, None, end))
            for node in m._paint_nodes():
                out.extend(self._paint(node, a))
        return out

    def _paint(self, node, a) -> list[Change]:
        """The member's paint on `node`: the outline's (no fill, the outline's stroke) in
        the first half, interpolated to its own (`cur`, its value at the start) in the
        second. The outline keeps the fill's colour and the stroke's opacity, and takes
        the stroke's own colour unless `stroke_color` is given (Manim's
        `get_stroke_color` of the outline, whose fill is already transparent, is the
        stroke's colour whatever its width), so only these change."""
        width = self.stroke_width * STROKE_WIDTH_UNIT

        def styled(outline):
            def value(p, cur):
                second, t = _halves(a(p))
                return tuple(X.where(second, _lerp(o, c, t), o) for o, c in zip(outline(cur), cur, strict=True))
            return value

        out = [Change(node, "fill_opacity", styled(lambda cur: (0.0,))),
               Change(node, "stroke_width", styled(lambda cur: (width,)))]
        if self.stroke_color is not None:
            color = tuple(float(c) for c in _paint_color(self.stroke_color))
            out.append(Change(node, "stroke_color", styled(lambda cur: color)))
        return out


# Manim's `get_outline` builds the outline copy each frame reads: a per-frame hook (MANIM_IDIOM).
idioms.install(DrawBorderThenFill, "class:DrawBorderThenFill")


class Write(DrawBorderThenFill):
    """Hand-writes `vmobject`: `DrawBorderThenFill` over its drawn members one after
    another, linear. Manim's defaults come from the number of drawn members `n`: a run
    time of 1 s below 15 members and 2 s from 15, a lag ratio of `min(4 / n, 0.2)`.

    Manim counts at `Write`'s own line. Here the count waits for the first reader of
    either default, and both are resolved together, once, from one walk, and held from
    then on (a copy holds them too): a group that holds the `Write` reads its run time
    when the group is built (its windows are fixed then, as Manim's are), else the
    compile reads it after the hand-over, where the members are settled. A family that
    grows after that read is drawn whole, at the defaults counted then.

    `reverse=True` writes the members in the opposite order (Manim inverts the family
    for the animation) and, unless `remover` says otherwise, takes the subject off
    screen at its end instead of putting it on at its start."""

    def __init__(self, vmobject, rate_func=linear, reverse: bool = False, *, run_time=None, lag_ratio=None,
                 remover=None, stroke_width: float = 2, stroke_color=None, reverse_rate_function: bool = False,
                 name: str | None = None, suspend_mobject_updating: bool = True, key: str | None = None):
        self._given = (run_time, lag_ratio)
        super().__init__(vmobject, run_time=1 if run_time is None else run_time, rate_func=rate_func,
                         stroke_width=stroke_width, stroke_color=stroke_color, introducer=not reverse,
                         lag_ratio=0.0 if lag_ratio is None else lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name,
                         remover=reverse if remover is None else remover,
                         suspend_mobject_updating=suspend_mobject_updating, key=key)
        self.reverse = reverse

    def _from_length(self) -> tuple:
        """Manim's `_set_default_config_from_length`, `(run_time, lag_ratio)`: counted at
        the first read and held."""
        held = self.__dict__.get("_defaults")
        if held is None:
            length = len(drawn_members(self.mobjects[0]))
            held = self.__dict__["_defaults"] = ((1 if length < 15 else 2), min(4.0 / max(1.0, length), 0.2))
        return held

    @property
    def length(self):
        if self.__dict__["_given"][0] is None:
            return ("fixed", self._from_length()[0])
        return self.__dict__["_length"]

    @length.setter
    def length(self, value) -> None:
        self.__dict__["_length"] = value

    @property
    def lag_ratio(self):
        if self.__dict__["_given"][1] is None:
            return self._from_length()[1]
        return self.__dict__["_lag_ratio"]

    @lag_ratio.setter
    def lag_ratio(self, value) -> None:
        self.__dict__["_lag_ratio"] = value

    def _members(self) -> list:
        return drawn_members(self.mobjects[0], inverted=self.reverse)


class Unwrite(Write):
    """`Write` run backwards: the members are erased from the last (`reverse=True`) and
    the subject is taken off screen at the end. With `reverse=False` the first member
    goes first and, as in Manim, the subject stays on screen with nothing drawn."""

    def __init__(self, vmobject, rate_func=linear, reverse: bool = True, *, run_time=None, lag_ratio=None,
                 remover=None, stroke_width: float = 2, stroke_color=None, name: str | None = None,
                 suspend_mobject_updating: bool = True, key: str | None = None):
        super().__init__(vmobject, rate_func=rate_func, reverse=reverse, run_time=run_time, lag_ratio=lag_ratio,
                         remover=remover, stroke_width=stroke_width, stroke_color=stroke_color,
                         reverse_rate_function=True, name=name, suspend_mobject_updating=suspend_mobject_updating,
                         key=key)


# -- a spiral in ----------------------------------------------------------------------------


class SpiralIn(_Prepared):
    """Puts `shapes` on screen, each of its shapes (`for shape in shapes`) flying in
    from `scale_factor` times its distance from the group's centre on a spiral that
    turns once about that centre while its own orientation stays, and fading in over
    the first `fade_in_fraction` of the progress.

    Manim moves the shapes when the animation is constructed and restores them every
    frame; at progress `a` (under the rate function; no lag) a shape is displaced from
    where it stands by `R(τa)(m - c + k(1 - a)(f - c)) - (m - c)`, with `c` the group's
    centre, `f` the shape's centre, `m` its centre of mass, all as they are when the
    animation starts, `k` the scale factor and `R` the turn about OUT. Its fill and
    stroke opacity are `min(o, a · o / fade_in_fraction)` of its own opacity `o` then,
    set on its whole family as Manim's `set_fill` sets it.

    Named difference: Manim moves the shapes to their starting places at the author's
    line, so a shape already on screen before the animation shows there until it
    starts; here it stays where it is until then."""

    def __init__(self, shapes, scale_factor: float = 8, fade_in_fraction=0.3, *, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, reverse_rate_function: bool = False, name: str | None = None,
                 remover: bool = False, suspend_mobject_updating: bool = True, key: str | None = None):
        super().__init__(shapes, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=True, key=key)
        self.scale_factor, self.fade_in_fraction = scale_factor, fade_in_fraction

    def _build(self) -> list[Change]:
        from palladion.mobject.animate import _Views

        whole = self.mobjects[0]
        refuse_typeset_items(whole, type(self).__name__)
        views = _Views(captured=True, builder=self)  # reads of the state when the animation starts
        c = views.view(whole).get_center()
        out: list[Change] = []
        for shape in list(whole):
            view = views.view(shape)
            f, m = view.get_center(), _center_of_mass(shape)
            out.extend(self._spiral(shape, m - c, (f - c) * self.scale_factor))
            out.extend(self._fade(shape, view.get_fill_opacity(), view.get_stroke_opacity()))
        return out

    def _spiral(self, shape, mc, fc) -> list[Change]:
        def offset(p):
            a = self.rate_func(p)  # Manim's `interpolate_mobject` applies it alone: no lag, no reversal
            v = [mc[i] + fc[i] * (1 - a) for i in range(3)]
            cos, sin = X.cos(C.TAU * a), X.sin(C.TAU * a)
            return (v[0] * cos - v[1] * sin - mc[0], v[0] * sin + v[1] * cos - mc[1], v[2] - mc[2])

        return [Change(node, "translation", lambda p, cur: tuple(x + d for x, d in zip(cur, offset(p), strict=True)))
                for node in shape.family_nodes()]

    def _fade(self, shape, fill, stroke) -> list[Change]:
        def faded(o):
            def value(p, cur):
                b = self.rate_func(p) * o / self.fade_in_fraction
                return (X.where(b < o, b, o),)  # Python's min(o, b)
            return value

        return [Change(node, prop, faded(o))
                for m in drawn_members(shape) for node in m._paint_nodes()
                for prop, o in (("fill_opacity", fill), ("stroke_opacity", stroke))]


def _center_of_mass(shape):
    """Manim's `get_center_of_mass` of `shape` when the animation starts: the mean of
    its family's control points, each member's own points under its world transform
    then (captured reads, AD7)."""
    total, count = [0.0, 0.0, 0.0], 0
    for m in drawn_members(shape):
        pts = getattr(m, "_pts", None)
        if pts is None or pts.dtype == object:
            raise NotImplementedError(f"SpiralIn turns each shape about its centre of mass, the mean of its control "
                                      f"points, and Python does not hold the points of {m!r}: spiral in paths")
        s, k = pts.sum(axis=0), len(pts)
        w = [m.node.read_world(e, captured=True) for e in range(16)]  # column-major
        for d in range(3):
            total[d] = total[d] + w[d] * s[0] + w[4 + d] * s[1] + w[8 + d] * s[2] + k * w[12 + d]
        count += k
    return np.array([t / count for t in total], dtype=object)


# -- shown by count -------------------------------------------------------------------------


def _trunc(x):
    """Python's `int()` of a number: toward zero."""
    return X.where(x < 0, X.ceil(x), X.floor(x))


class ShowIncreasingSubsets(_Prepared):
    """Shows the subject's submobjects by count: at each frame the first
    `int(int_func(rate(a) · n))` of the `n` submobjects at opacity 1 and the rest at
    opacity 0, as Manim's `set_opacity` (fill and stroke, over each one's family).
    Manim sets the opacity outright: a submobject shown is opaque, whatever its own
    opacity was (an unfilled shape is filled), and so it stays after the animation.

    The opacity is the paint of the nodes that draw each submobject's family; presence
    is untouched (the subject is on screen throughout, as in Manim). A typeset subject
    (a `Text`, an equation), whose submobjects in Manim are its letters or glyphs, is
    refused until those are members here."""

    def __init__(self, group, suspend_mobject_updating: bool = False, int_func=np.floor,
                 reverse_rate_function: bool = False, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 name: str | None = None, introducer: bool = False, remover: bool = False, key: str | None = None):
        super().__init__(group, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.int_func = int_func

    def _submobjects(self) -> list:
        return list(self.mobjects[0].submobjects)

    def _count(self, p, n: int):
        """How many of the `n` submobjects Manim's `update_submobject_list` is given
        (`all_submobs[:index]`, Python's slice: a negative index counts from the end)."""
        r = self.rate_func(p)
        value = 1 - r if self.reverse_rate_function else r
        index = _trunc(self.int_func(value * n))
        return X.where(index >= 0, index, n + index)

    def _opacity(self, p, i: int, n: int):
        return X.where(i < self._count(p, n), 1.0, 0.0)

    def _build(self) -> list[Change]:
        refuse_typeset_items(self.mobjects[0], type(self).__name__)
        subs = self._submobjects()
        n = len(subs)
        return [Change(node, prop, lambda p, cur, i=i: (self._opacity(p, i, n),))
                for i, s in enumerate(subs) for m in drawn_members(s) for node in m._paint_nodes()
                for prop in ("fill_opacity", "stroke_opacity")]


class ShowSubmobjectsOneByOne(ShowIncreasingSubsets):
    """Shows the subject's submobjects one at a time (`for mobject in group`): at each
    frame the last of the first `int(ceil(rate(a) · n))` at opacity 1, the others at 0.

    Manim sets only the first `count` each frame and leaves those past it as the last
    frame left them. While the count never decreases that is 0, which is what is written
    here. Where it decreases (a rate function that turns back, such as
    `there_and_back`, or `reverse_rate_function=True` with any), Manim's result depends
    on which counts its frames happened to reach: a submobject it showed and then
    counted back past stays opaque there, where here it is 0 (a named difference)."""

    def __init__(self, group, int_func=np.ceil, *, suspend_mobject_updating: bool = False,
                 reverse_rate_function: bool = False, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 name: str | None = None, introducer: bool = False, remover: bool = False, key: str | None = None):
        from palladion.mobject import Group
        from palladion.mobject.handle import Mobject

        if not isinstance(group, Mobject):  # Manim's `Group(*group)` of any iterable of mobjects
            group = list(group)
            _handles_only(group, type(self).__name__)
            group = Group(*group)
        super().__init__(group, suspend_mobject_updating=suspend_mobject_updating, int_func=int_func,
                         reverse_rate_function=reverse_rate_function, run_time=run_time, rate_func=rate_func,
                         lag_ratio=lag_ratio, name=name, introducer=introducer, remover=remover, key=key)

    def _submobjects(self) -> list:
        return list(self.mobjects[0])  # Manim's `Group(*group)`: the group as it iterates

    def _opacity(self, p, i: int, n: int):
        shown = X.minimum(X.maximum(self._count(p, n), 0.0), float(n))
        return X.where(X.eq(shown - 1, i), 1.0, 0.0)


__all__ = ["ShowPartial", "Create", "Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn",
           "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"]
