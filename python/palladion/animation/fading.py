"""Manim's fading animations (C3 V5): `FadeIn`, `FadeOut`.

Ported from `manim/animation/fading.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim fades a copy to nothing
(`faded.fade(1)`), shifts and scales it, and interpolates between it and the subject:
`FadeIn` from the faded copy, `FadeOut` to it. Here the fade is each subject node's
opacity, which multiplies what the node and its subtree paint (so a fill at 0.5 shows
`0.5 · progress`, as Manim's interpolated fill does), and the shift and scale are
recorded on the kernel's view (`recorded.py`). Several subjects are one collection, as
Manim's `Group(*mobjects)`: one about-point for the scale.

`FadeOut` leaves its subject as it was before it, off screen: Manim's
`clean_up_from_scene` removes it and then calls `interpolate(0)`, so an object added
again later shows whole.
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.timeline.animation import Change, _handles_only

from .recorded import Recorded


def _as_it_was(cur):
    return cur


class _Fade(Recorded):
    """`shift`: the vector the subject travels while it fades; `target_position`, a point
    or a mobject (its centre), where no shift is given: the place it fades in from or out
    to; `scale`: the factor of the faded end, about the subject's centre there."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None, fade_in: bool):
        name = type(self).__name__
        if not mobjects:
            raise TypeError(f"{name} takes at least one mobject")
        _handles_only(mobjects, name)
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key,
                         backwards=fade_in)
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
            target.scale(self.scale_factor)

    def _read_handles(self) -> list:
        from palladion.mobject.handle import Mobject

        return [self.target_position] if self.point_target and isinstance(self.target_position, Mobject) else []

    def _set_up(self):
        """At the hand-over: the chain, and under a lag the drawn members, which fade one
        after another, so the family is asked for them here (an equation declares its
        glyphs)."""
        super()._set_up()
        return self.mobjects[0].family_members_with_points() if self.lag_ratio else None

    def _faded(self) -> list[tuple]:
        """`(node, index, count)` of each node whose opacity fades: the subjects' nodes
        together (those no other subject holds: opacity multiplies down the tree), or
        under a lag each drawn member's in Manim's order."""
        if not self.lag_ratio:
            return [(n, 0, 1) for n in self.outermost_subjects()]
        members = self._ready()
        return [(m.node, i, len(members)) for i, m in enumerate(members)]

    def changes(self) -> list[Change]:
        out = []
        for n, i, count in self._faded():
            if self.fade_in:
                base = n.base("opacity")
                tween = (0.0, base, self.rate_func) if count == 1 else None
                out.append(Change(n, "opacity", lambda p, cur, base=base, i=i, count=count:
                                  (base * self.alpha(p, i, count),), tween=tween))
            else:
                out.append(Change(n, "opacity", lambda p, cur, i=i, count=count:
                                  (cur[0] * (1.0 - self.alpha(p, i, count)),)))
        out.extend(super().changes())
        if not self.fade_in:  # it ends as it began, off screen
            out = [Change(c.node, c.prop, c.value, stretches=c.stretches, finish=_as_it_was) for c in out]
        return out


class FadeIn(_Fade):
    """Puts its subjects on screen and fades them in from nothing, from `shift` behind
    their place (or from `target_position`) and from `scale` times their size."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, key=key, fade_in=True)

    def introduces(self):
        return self.mobjects


class FadeOut(_Fade):
    """Fades its subjects out to nothing, travelling `shift` (or to `target_position`)
    and to `scale` times their size, and takes them off screen."""

    def __init__(self, *mobjects, shift=None, target_position=None, scale: float = 1, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(*mobjects, shift=shift, target_position=target_position, scale=scale, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, key=key, fade_in=False)

    def removes(self):
        return self.mobjects


def _times(v, k: float):
    from palladion.mobject import as_point

    return as_point(v) * k


def _is_one(v) -> bool:
    return isinstance(v, (int, float)) and v == 1


__all__ = ["FadeIn", "FadeOut"]
