"""Manim's specialized animations (C3 V5): `Broadcast`.

Ported from `manim/animation/specialized.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `Broadcast` copies the subject `n_mobs`
times, moves each copy to the focal point, saves it, shrinks it to `initial_width` at
`initial_opacity`, and plays a `LaggedStart` of `Restore`s. Here each copy is a handle
the animation makes (introduced at its start, removed at its end unless `remover` is
False, keyed `<key>.copy<i>` under the constructor's `key=`, as `indication.py` holds
the mobjects an animation makes), and its member is the interpolation between the two
states, as an affine map of progress on its nodes from the copy's box when the
broadcast starts, with its opacity a tween.

A copy is `copy()`'s: the subject's values before the timeline (AD2, the `copy` row),
where Manim's is the subject as it stands when the line runs. Every copy is moved to
the focal point, so an earlier move of the subject makes no difference; an earlier
scale, turn or change of paint does.
"""

from __future__ import annotations

from palladion import expr as X
from palladion.mobject import as_point, at_start
from palladion.mobject.handle import family_nodes
from palladion.theme import constants as C
from palladion.timeline.animation import Change, _handles_only
from palladion.timeline.composition import LaggedStart

from ._base import ManimGroup, ScoreValue
from ._direct import own_scale
from .indication import child_key, key_copy
from .recorded import Recorded


class _Restore(Recorded):
    """One copy's member, Manim's `Restore(mob)`: from the copy at `initial_width` about
    the focal point (its base paint is the start's) to the copy at full size there (the
    end's paint recorded on the chain)."""

    _SAID = "Broadcast"
    focal_point = ScoreValue(vector=True)

    def __init__(self, copy, focal_point, initial_width: float, final_opacity: float, fill: bool, remover: bool):
        super().__init__(copy, introducer=True, remover=remover)
        self.focal_point, self.initial_width = focal_point, initial_width
        self.final_opacity, self.fill = final_opacity, fill

    def _record(self, target) -> None:
        if self.fill:
            target.set_opacity(self.final_opacity)
        else:
            target.set_stroke(opacity=self.final_opacity)

    def _set_up(self) -> tuple:
        own_scale(self.mobjects[0], "Broadcast", "sizes each copy to `initial_width`", grows=False)
        super()._set_up()
        v = at_start(self.mobjects[0])
        return v.get_center(), v.width, family_nodes(self.mobjects, "Broadcast")

    def changes(self) -> list[Change]:
        """Manim's points at progress a: `(1 - a) S0 + a S1`, `S1` the copy moved to the
        focal point `f` and `S0` that scaled by `k0 = initial_width / width` about `f`;
        of the copy's own points `x` (centre `c` at the start) that is `f + m (x - c)`,
        `m = (1 - a) k0 + a`: on a node, `T -> f + m (T - c)` and the scale times m. A copy
        of no width is not resized (Manim's `rescale_to_fit` leaves it): `k0 = 1`."""
        c, width, nodes = self._ready()
        flat = X.eq(width, 0.0)
        k0 = X.where(flat, 1.0, self.initial_width / X.where(flat, 1.0, width))
        f = self.focal_point

        def m(p):
            a = self.alpha(p)
            return (1 - a) * k0 + a

        out = super().changes()
        for node in nodes:
            out.append(Change(node, "translation", lambda p, cur: tuple(f[i] + m(p) * (cur[i] - c[i]) for i in range(3))))
            out.append(Change(node, "scale", lambda p, cur: tuple(m(p) * x for x in cur)))
        return out


def _stands_alone(copy, mobject) -> None:
    """Refuses a copy drawn inside another node: a copy of a part of an equation (or of
    any member an owner draws) stays in its owner, where `Broadcast` puts each copy on the
    scene by itself, at the focal point."""
    for n in family_nodes([copy], "Broadcast"):
        if n.parent is not None:
            raise NotImplementedError(f"Broadcast of {mobject!r}: a copy of it is drawn inside "
                                      f"{n.parent.type_name} (a copy of a part stays in its owner), and Broadcast puts "
                                      "each copy on the scene by itself: broadcast the whole, or a shape")


class Broadcast(ManimGroup, LaggedStart):
    """`n_mobs` copies of `mobject` growing from `initial_width` at `focal_point` to its
    size there, one after another (`lag_ratio`), their opacity going from
    `initial_opacity` to `final_opacity` (fill and stroke for a filled subject, else the
    stroke's); taken off at the end when `remover`. The other keywords are the
    `LaggedStart`'s.

    The copies are of `mobject` as it was before the timeline, where Manim copies it as it
    stands when the line runs: a scale, turn or change of paint it was given on the
    timeline before is not in them (an earlier move makes no difference: each copy goes to
    `focal_point`).

    The copies are made here, when the animation is constructed, as Manim makes them in
    its constructor: a member added to `mobject` after this line is in no copy, and the
    copies draw the family it had when the animation was built."""

    focal_point = ScoreValue(vector=True)

    def __init__(self, mobject, focal_point=C.ORIGIN, n_mobs: int = 5, initial_opacity: float = 1,
                 final_opacity: float = 0, initial_width: float = 0.0, remover: bool = True, lag_ratio: float = 0.2,
                 run_time=3, *, key: str | None = None, **kwargs):
        _handles_only([mobject], type(self).__name__)
        self._copied_source = mobject
        self.focal_point = as_point(focal_point, "Broadcast.focal_point")
        self.n_mobs, self.initial_opacity, self.final_opacity = n_mobs, initial_opacity, final_opacity
        self.initial_width = initial_width
        fill = bool(mobject.fill_opacity)
        members = []
        for i in range(n_mobs):
            copy = key_copy(mobject.copy(), child_key(key, f"copy{i}"))
            _stands_alone(copy, mobject)
            if fill:
                copy.set_opacity(initial_opacity)
            else:
                copy.set_stroke(opacity=initial_opacity)
            members.append(_Restore(copy, self.focal_point, initial_width, final_opacity, fill, remover))
        super().__init__(*members, run_time=run_time, lag_ratio=lag_ratio, key=key, **kwargs)


__all__ = ["Broadcast"]
