"""Manim's fading animations (C3 V5): `FadeIn`, `FadeOut`.

Ported from `manim/animation/fading.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim fades a copy to nothing
(`faded.fade(1)`), shifts and scales it, and interpolates between it and the subject:
`FadeIn` from the faded copy, `FadeOut` to it. Here the fade is each subject node's
opacity, which multiplies what the node and its subtree paint (so a fill at 0.5 shows
`0.5 · progress`, as Manim's interpolated fill does), and the shift and scale are
recorded on the kernel's view (`recorded.py`). Several subjects are one collection, as
Manim's `Group(*mobjects)`: one about-point for the scale.

`FadeOut` takes its subject off screen and leaves it as its progress 0 shows it: Manim's
`clean_up_from_scene` removes it and then calls `interpolate(0)`, so an object added
again later shows whole, or faded where `reverse_rate_function` makes progress 0 the
faded end.
"""

from __future__ import annotations

import numbers
from dataclasses import replace

from palladion import expr as X
from palladion.core import PLACING
from palladion.mobject.lag import lag_units
from palladion.mobject.values import is_expr
from palladion.timeline.animation import Change, _handles_only

from ._base import ScoreValue
from .recorded import Recorded
from palladion.mobject.handle import Mobject, family_nodes


def _as_it_was(cur):
    return cur


def _at_start(value):
    return lambda cur: value(0.0, cur)


class _Fade(Recorded):
    """`shift`: the vector the subject travels while it fades; `target_position`, a point
    or a mobject (its centre), where no shift is given: the place it fades in from or out
    to; `scale`: the factor of the faded end, about the subject's centre there."""

    _mapped_props = PLACING  # it is drawn of the object as what that follows has it at each instant
    shift_vector = ScoreValue(vector=True)
    target_position = ScoreValue(vector=True)

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, fade_in: bool, **kwargs):
        name = type(self).__name__
        if not mobjects:
            raise TypeError(f"{name} takes at least one mobject")
        _handles_only(mobjects, name)
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
        super().__init__(mobject, backwards=fade_in, **kwargs)
        self.fade_in = fade_in
        self.point_target = shift is None and target_position is not None
        self._translation_offset = not self.point_target
        self.shift_vector, self.target_position, self.scale_factor = shift, target_position, scale

    def _record(self, target) -> None:
        """The faded end, as Manim's `_create_faded_mobject` builds it: shifted, then scaled."""
        if self.point_target:
            target.move_to(self.target_position)
        elif self.shift_vector is not None:
            target.shift(_times(self.shift_vector, -1.0) if self.fade_in else self.shift_vector)
        if not _is_one(self.scale_factor):
            from ._direct import own_scale

            own_scale(self.mobjects[0], type(self).__name__, "scales its faded end", grows=False)
            target.scale(self.scale_factor)

    def _read_handles(self) -> list:
        return [self.target_position] if self.point_target and isinstance(self.target_position, Mobject) else []

    def _set_up(self) -> list[tuple]:
        """At the hand-over: the chain, and `(node, index, count)` of each node whose
        opacity fades: the subjects' nodes together (those no other subject holds: opacity
        multiplies down the tree), or under a lag each member's it goes over (`mobject.lag`:
        the letters of one text, a text in a collection whole), never the node of an owner that carries
        others, whose opacity would multiply theirs (`_painted`)."""
        super()._set_up()
        self._paint_fade = None
        if (staged := self.__dict__.get("_staged")) is not None:
            last = 1 + max(at for _, _, at in staged)
            return [(n, at, last) for m, _, at in staged for n in family_nodes([m], "FadeIn")]
        if not self.lag_ratio:
            subjects = [(n, 0, 1) for n in self.outermost_subjects()]
            if len(subjects) > 1:
                from palladion.core import Tracker
                from palladion.core.nodes import SurfaceMark

                # A painted pane or copied mark may need the fade separately from its own opacity (three_d/laid.py).
                # Put it on the same clock, including any enclosing AnimationGroup.
                stack = [n for n, _, _ in subjects]
                while stack:
                    node = stack.pop()
                    if isinstance(node, SurfaceMark):
                        self._paint_fade = Tracker()
                        self._paint_fade.value = (1., 0.)
                        break
                    stack.extend(node.children)
            return subjects
        members = _painted(lag_units(self.mobjects[0]), type(self).__name__)
        return [(m.node, i, len(members)) for i, m in enumerate(members)]

    def changes(self) -> list[Change]:
        faded = self._ready()
        out = []
        for n, i, count in faded:
            if self.fade_in:
                base = n.base("opacity")
                tween = (0.0, base, self.rate_func) if count == 1 and not self.reverse_rate_function else None
                out.append(Change(n, "opacity", lambda p, cur, base=base, i=i, count=count:
                                  (base * self.alpha(p, i, count),), tween=tween))
            else:
                # An opacity that follows a value (a mark's, on a range that moves) goes on following it.
                live = n.base("opacity") if is_expr(n.base("opacity")) else None
                out.append(Change(n, "opacity", lambda p, cur, live=live, i=i, count=count:
                                  ((cur[0] if live is None else live) * (1.0 - self.alpha(p, i, count)),)))
        if self._paint_fade is not None:
            out.append(Change(self._paint_fade, "value", lambda p, cur: (self.alpha(p) if self.fade_in else 1 - self.alpha(p), 0.)))
        follows = {id(n) for n, _, _ in faded if is_expr(n.base("opacity"))}
        out.extend(super().changes())
        if not self.fade_in:  # off screen, as `interpolate(0)` leaves it
            whole = all(_is_zero(self.alpha(0.0, i, count)) for _, i, count in faded)
            out = [replace(c, tween=None, finish=_as_it_was if whole and not (c.prop == "opacity" and id(c.node) in follows)
                           else _at_start(c.value)) for c in out]
        return out


class FadeIn(_Fade):
    """Puts its subjects on screen and fades them in from nothing, from `shift` behind
    their place (or from `target_position`) and from `scale` times their size.

    `lag_ratio` starts them one after another: `FadeIn(text, lag_ratio=.3)` letter by letter,
    `FadeIn(group, lag_ratio=.3)` member by member, a text in the group one member whole."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, **kwargs):
        staged = None
        if len(mobjects) == 1 and shift is None and target_position is None and "lag_ratio" not in kwargs and _is_one(scale):
            staged = _names_in_stages(mobjects[0], kwargs)
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, fade_in=True,
                         introducer=True, **kwargs)
        if staged is not None:
            self._staged = staged

    def changes(self) -> list[Change]:
        out = super().changes()
        staged = self.__dict__.get("_staged")
        if staged is not None:  # a name's leader is drawn from its part to the words
            last = 1 + max(at for _, _, at in staged)
            out += [Change(m.node, "trim_end", lambda p, cur, at=at: (self.alpha(p, at, last),)) for m, grows, at in staged if grows]
        return out


def _names_in_stages(subject, kwargs: dict) -> list | None:
    """Names on things (`scene.camera.labels`) come on one after another, each its dot, its leader and its words, in a time that
    follows from how many there are; None for anything else."""
    if not getattr(subject, "_comes_on", None):
        return None
    from palladion.three_d.labels import _IN, _STEP, stages

    if not (staged := stages(subject)):
        return None
    kwargs["lag_ratio"] = _STEP / _IN
    kwargs.setdefault("run_time", _IN + _STEP * max(at for _, _, at in staged))
    return staged


class FadeOut(_Fade):
    """Fades its subjects out to nothing, travelling `shift` (or to `target_position`)
    and to `scale` times their size, and takes them off screen. `lag_ratio` as `FadeIn`'s."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, **kwargs):
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, fade_in=False,
                         remover=True, **kwargs)


def _painted(members: list, what: str) -> list:
    """The members a lagged fade staggers: those whose node carries no other member's.
    A rigid owner counts among the members with points (its members' points move as
    one), but paints nothing itself, and its node's opacity multiplies all it carries,
    so it takes no share of the lag (Manim's group, which has no points, has none). A
    node that carries members and paints as well cannot be faded apart from them by its
    opacity, and is refused."""
    below = set()
    for m in members:
        n = m.node.parent
        while n is not None:
            below.add(id(n))
            n = n.parent
    out = []
    for m in members:
        if id(m.node) not in below:
            out.append(m)
        elif any(hasattr(m.node, prop) for prop in ("fill_opacity", "stroke_opacity")):
            raise NotImplementedError(f"{what} with a lag fades each member on its own, and {m!r} paints and also "
                                      "carries other members, whose opacity its own multiplies: fade it without a "
                                      "lag, or fade its members as a group of their own")
    return out


def _times(v, k: float):
    from palladion.mobject import as_point

    return as_point(v) * k


def unwrapped(v):
    """`v`, a 0-d NumPy array of numbers or of objects given as the number or the object it
    holds (`.item()`); anything else, a higher-dimensional array included, as it is."""
    import numpy as np

    if isinstance(v, np.ndarray) and v.ndim == 0 and (v.dtype.kind in "iuf" or v.dtype == object):
        return v.item()
    return v


def shown(v) -> str:
    """`v` as a refusal shows it: an expression by its bounded rendering (deep or shared
    graphs included), anything else by `repr`."""
    v = unwrapped(v)
    return v._shown() if isinstance(v, X.Expr) else repr(v)


def known_number(v) -> float | None:
    """`v` as a number where it is one known when the timeline is built: a Python or
    NumPy real (`np.float32(0)` included), or an expression of no free variable (no time,
    parameter or loop leaf: a constant); else None. Judged the same whether `==` of
    an expression is identity or a traced condition (C1's K1.j)."""
    v = unwrapped(v)
    if isinstance(v, X.Expr):
        if v.has_time or v.has_param or v.has_loop:
            return None
        return float(v)
    if isinstance(v, numbers.Real):
        return float(v)
    return None


def _is_zero(v) -> bool:
    """Whether `v` is known to be 0 (`known_number`); an expression that varies is not,
    whatever its `==` builds."""
    return known_number(v) == 0


def _is_one(v) -> bool:
    return known_number(v) == 1


__all__ = ["FadeIn", "FadeOut"]
