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
        """Refuses a fade in of a node a reversed `FadeOut` left faded, unless every painted
        node below it has its fill and its stroke set again after that FadeOut by a writer
        proved to end at a constant (its rate function exactly 1 at its end, not reversed,
        its end a number: `compiler.held`). Manim's `FadeOut` ends with `interpolate(0)`
        (fading.py:190-192), leaving the members faded under a reversed rate function, and
        its `FadeIn` fades in to the subject as it stands when it starts (`create_target`
        returns the mobject, fading.py:139-140; `Transform.begin` copies it,
        transform.py:203-204), so what is faded stays faded (an ordinary FadeOut between
        starts from the faded state and leaves it, its clean-up at 0); here the fade in
        would bring it back to its own opacity."""
        super()._check(compiler)
        stays = []  # (handle or node, fraction kept, channels faded)
        for n, _, _ in self._ready():
            faded = [(w, f) for w in compiler.writers(n, "opacity") if isinstance(w, FadeOut)
                     and w is not self and compiler.before(w, self) for f in [w._kept(n)] if f != 1.0]
            if not faded:
                continue
            w, kept = faded[-1]
            painted = [k for k in _subtree_nodes(n) if hasattr(k, "fill_opacity") and hasattr(k, "stroke_opacity")]
            channels = [prop for prop in ("fill_opacity", "stroke_opacity")
                        if not painted or not all(_set_whole_after(compiler, k, prop, w, self) for k in painted)]
            if channels:
                stays.append((n, kept, channels))
        if not stays:
            return
        names = {id(h.node): h for m in self.mobjects for h in m.get_family() if getattr(h, "node", None) is not None}
        def share(kept):
            return "an amount not known now" if kept is None else "none" if kept == 0 else f"{kept:g} of it"

        which = ", ".join(f"{names.get(id(n), n.type_name)!r} (its {' and '.join(c.split('_')[0] for c in ch)}, "
                          f"keeping {share(kept)})" for n, kept, ch in stays)
        whole = all(kept == 0 and len(ch) == 2 for _, kept, ch in stays)
        alone = {id(n) for n, _, _ in stays} == {id(n) for n, _, _ in self._ready()}
        if whole and (alone or not self.lag_ratio):
            others = "" if alone else ", beside FadeIn of the others without them (in a Parallel)"
            remedy = (f"Write Add(x) then Wait({self.run_time!r}) in its place for what stays faded{others}: it draws "
                      "that faded throughout, as Manim's FadeIn does")
        else:
            remedy = ("No form here builds this fade in yet: Manim fades it in from nothing to the part of its "
                      "opacity a FadeOut left")
        raise NotImplementedError(
            f"FadeIn of {self.mobjects[0]!r} fades in what a FadeOut with a reversed rate function left faded at its "
            f"end (Manim's clean-up interpolates it at 0): {which}. Manim's FadeIn fades in to what it fades as it "
            f"stands when it starts, so that stays as faded, where this build would fade it in to its own opacity. "
            f"{remedy}")


def _set_whole_after(compiler, node, prop: str, fade_out, fade_in) -> bool:
    """Whether `node.prop` is last written, between `fade_out` and `fade_in`, by a writer that
    ends at a constant: its rate function exactly 1 at its end (`rate_func(1) == 1`, not
    reversed; there_and_back is not) and the value held when `fade_in` starts a number."""
    from palladion.ir.diagnostics import DiagnosticError

    ws = [w for w in compiler.writers(node, prop) if w is not fade_in and compiler.before(w, fade_in)]
    if not ws or ws[-1] is fade_out or not compiler.before(fade_out, ws[-1]):
        return False
    last = ws[-1]
    try:
        ends = float(last.rate_func(1.0)) == 1.0 and not getattr(last, "reverse_rate_function", False)
    except (TypeError, ValueError, DiagnosticError):
        return False
    return ends and compiler.held(node, prop, at=fade_in) is not None


class FadeOut(_Fade):
    """Fades its subjects out to nothing, travelling `shift` (or to `target_position`)
    and to `scale` times their size, and takes them off screen."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, **kwargs):
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, fade_in=False,
                         remover=True, **kwargs)

    def _kept(self, node) -> float | None:
        """The share of its opacity `node` keeps after the clean-up (Manim's `interpolate(0)`:
        `1 - alpha(0)`, as `changes` writes it), 1.0 where this FadeOut does not fade it,
        None where that is not a number known now."""
        for n, i, count in self._ready():
            if n is node:
                try:
                    return min(max(1.0 - float(self.alpha(0.0, i, count)), 0.0), 1.0)
                except (TypeError, ValueError, DiagnosticError):
                    return None
        return 1.0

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
