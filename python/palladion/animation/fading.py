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

from dataclasses import replace

from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.animation import Change, _handles_only

from .recorded import Recorded


def _as_it_was(cur):
    return cur


def _at_start(value):
    return lambda cur: value(0.0, cur)


class _Fade(Recorded):
    """`shift`: the vector the subject travels while it fades; `target_position`, a point
    or a mobject (its centre), where no shift is given: the place it fades in from or out
    to; `scale`: the factor of the faded end, about the subject's centre there."""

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
        from palladion.mobject.handle import Mobject

        return [self.target_position] if self.point_target and isinstance(self.target_position, Mobject) else []

    def _set_up(self) -> list[tuple]:
        """At the hand-over: the chain, and `(node, index, count)` of each node whose
        opacity fades: the subjects' nodes together (those no other subject holds: opacity
        multiplies down the tree), or under a lag each painted member's in Manim's order
        (an equation declares its glyphs here), never the node of an owner that carries
        others, whose opacity would multiply theirs (`_painted`)."""
        super()._set_up()
        if not self.lag_ratio:
            return [(n, 0, 1) for n in self.outermost_subjects()]
        from .reveal import refuse_lagged_glyphs

        self.__dict__["_staggered"] = self.mobjects[0].family_members_with_points()
        refuse_lagged_glyphs(self)
        members = _painted(self.mobjects[0].family_members_with_points(), type(self).__name__)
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
                out.append(Change(n, "opacity", lambda p, cur, i=i, count=count:
                                  (cur[0] * (1.0 - self.alpha(p, i, count)),)))
        out.extend(super().changes())
        if not self.fade_in:  # off screen, as `interpolate(0)` leaves it
            whole = all(_is_zero(self.alpha(0.0, i, count)) for _, i, count in faded)
            out = [replace(c, tween=None, finish=_as_it_was if whole else _at_start(c.value)) for c in out]
        return out


class FadeIn(_Fade):
    """Puts its subjects on screen and fades them in from nothing, from `shift` behind
    their place (or from `target_position`) and from `scale` times their size."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, **kwargs):
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, fade_in=True,
                         introducer=True, **kwargs)

    def _check(self, compiler) -> None:
        """Refuses a fade in of a node whose last opacity writer before it is a `FadeOut`
        that left it faded (its reversed rate function: `_leaves_faded`). Manim's `FadeOut`
        ends with `interpolate(0)` (fading.py:190-192) and its `FadeIn` fades in to the
        subject as it stands when it starts (`create_target` returns the mobject,
        fading.py:139-140; `Transform.begin` copies it, transform.py:203-204), so the
        subject stays faded; here it would fade in to its own opacity."""
        super()._check(compiler)

        def earlier(node, prop, after=None):
            return [w for w in compiler.writers(node, prop) if w is not self and compiler.before(w, self)
                    and (after is None or (w is not after and compiler.before(after, w)))]

        for n, _, _ in self._ready():
            out = earlier(n, "opacity")
            if not (out and isinstance(out[-1], FadeOut) and out[-1]._leaves_faded()):
                continue
            # Manim's `set_opacity` after it sets every painted member's fill and stroke: the
            # FadeIn then fades in to that, drawn whole here as there. Anything less is refused.
            painted = [k for k in _subtree_nodes(n) if hasattr(k, "fill_opacity") and hasattr(k, "stroke_opacity")]
            if painted and all(earlier(k, prop, out[-1]) for k in painted
                               for prop in ("fill_opacity", "stroke_opacity")):
                continue
            w, subject = out[-1], self.mobjects[0]
            raise NotImplementedError(
                f"FadeIn of {subject!r} follows FadeOut at line {w.site[1]}, whose reversed rate function leaves "
                f"it faded at its end (Manim's clean-up interpolates it at 0), and Manim's FadeIn fades in to "
                f"{subject!r} as it stands when it starts, so it stays faded, where this build would fade it in "
                f"to its own opacity. Write Add(x) then Wait({self.run_time!r}) in its place, x being "
                f"{subject!r}: it draws {subject!r} faded throughout, as Manim's FadeIn does")


class FadeOut(_Fade):
    """Fades its subjects out to nothing, travelling `shift` (or to `target_position`)
    and to `scale` times their size, and takes them off screen."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, **kwargs):
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, fade_in=False,
                         remover=True, **kwargs)

    def _leaves_faded(self) -> bool:
        """Whether its clean-up leaves a member faded: Manim's `interpolate(0)` gives a
        member an alpha above 0 (a reversed rate function), its opacity `1 - alpha` as
        `changes` writes it; an alpha not known as a number counts as faded."""
        for _, i, count in self._ready():
            try:
                if float(self.alpha(0.0, i, count)) > 0:
                    return True
            except (TypeError, ValueError, DiagnosticError):
                return True
        return False

    def _ends_invisible(self) -> bool:
        """Its subjects end at opacity 0 by construction, where its rate function ends at 1
        (`rate_func(1) == 1` as a number) and it is not reversed: then it draws nothing at
        its end (the frame-clock guard's G3 exemption). Where that value cannot be read as a
        number (a rate that reads a tracker or the time gives an expression), the exemption
        does not hold, and G3 applies."""
        if self.reverse_rate_function:
            return False
        try:
            return float(self.rate_func(1.0)) == 1.0
        except (TypeError, ValueError, DiagnosticError):
            return False


def _subtree_nodes(node) -> list:
    """`node` and every node below it."""
    out, stack = [], [node]
    while stack:
        n = stack.pop()
        out.append(n)
        stack.extend(getattr(n, "children", ()))
    return out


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
    from palladion import expr as X

    v = unwrapped(v)
    return v._shown() if isinstance(v, X.Expr) else repr(v)


def known_number(v) -> float | None:
    """`v` as a number where it is one known when the timeline is built: a Python or
    NumPy real (`np.float32(0)` included), or an expression of no free variable (no time,
    input, parameter or loop leaf: a constant); else None. Judged the same whether `==` of
    an expression is identity or a traced condition (C1's K1.j)."""
    import numbers

    from palladion import expr as X

    v = unwrapped(v)
    if isinstance(v, X.Expr):
        if v.has_time or v.has_runtime_input or v.has_param or v.has_loop:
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
