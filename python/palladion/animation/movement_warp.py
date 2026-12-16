"""Manim's `Homotopy` as a warp (C3 V5, AD8; M4's pilot).

Ported from `manim/animation/movement.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `interpolate_submobject` resets each
drawn member to its starting points and applies `homotopy(x, y, z, alpha)` to them
through `VMobject.apply_function`: anchors through the map, each handle carried with its
anchor (pulled to 0.01 of its distance, mapped, pushed back by 100). Here each drawn
member's node gets one warp clip (the core's `warp`), whose map is that function, traced
once when the animation is written with each member's time bound into it: `(x, y)` is
the point captured at the clip's start in the scene's coordinates (the
geometry as it stands then, so a subject moved or turned earlier on the timeline is
warped from there), and Manim's `alpha` is the member's progress under the rate function
and the lag (`alpha(p, i, n)`), as `get_sub_alpha` gives it. The engine carries handles
as Manim does and holds the map at progress 1 after the clip.

- **A function that cannot be traced** (a branch on a value, a call into a library the
  tracer does not know, `math` on a coordinate) is refused at the author's line with the
  tracer's reason; nothing is sampled. Its form would be a stepped bake of the points,
  which does not exist yet. A homotopy written with numpy's functions on its arguments,
  a branch as `np.where`, traces.
- **A function that moves `z`** is refused: a node's warp maps the two coordinates of its
  plane, and holds each point's z. One whose z' is not z itself is refused on a member not
  known to lie on z = 0 when it starts. Manim passes each point's `z`: here, where the
  function reads it, the point's depth when the clip starts, its points' own depth
  through the node's captured world transform (`_warp.py`).
- **Handles** are Manim's for each member: carried, or smoothed after the map where the
  member's `make_smooth_after_applying_functions` is set (the warp's `smooth_handles`); a
  handle factor other than Manim's 0.01 is refused.
- **`apply_function_kwargs`** are accepted and change nothing, as in the pinned release
  (`VMobject.apply_function` calls `Mobject.apply_function` without them); any other
  key is Manim's `TypeError`.

As a member of a lagged group (`AnimationGroup`, `LaggedStart`) its warps run on the
group's clock (`Compiler.clock`), as Manim begins every member with the group: written
over the group's interval, the points captured at its start, the map at the member's
clamped progress there (0 before its start, a start between two frames included).
"""

from __future__ import annotations

from palladion import expr as X
from palladion.rate import smooth

from ._base import ManimAnimation
from .reveal import refuse_lagged_glyphs
from ._warp import Z, check_depth, keeps_z, member_smooths, point_map, reads, warped

_APPLY_FUNCTION_KWARGS = ("about_point", "about_edge")


def traced(homotopy, what: str):
    """`homotopy` checked to trace into a plane's map: `((x', y'), plane)`, its outputs at
    `(x, y, z, t)` as expressions of params 0, 1, 3 and 2, and whether it keeps z only on
    the plane z = 0 (`_warp.keeps_z`). Raises with the tracer's reason, or where it moves
    z."""
    if not callable(homotopy):
        raise TypeError(f"{what}: the homotopy is a function (x, y, z, t) -> (x', y', z'), not "
                        f"{type(homotopy).__name__}")
    try:
        out = homotopy(X.param(0), X.param(1), Z, X.param(2))
        out = tuple(X.lift(o) for o in out)
    except Exception as e:  # what the tracer met: its own reason, kept as the cause
        raise TypeError(f"{what}: its homotopy cannot be traced into the warp's map, so it is refused rather than "
                        f"sampled: {str(e).rstrip('.')}. The form for a function that cannot be traced is a stepped "
                        "bake of the points, which does not exist yet; one written with numpy's functions on its "
                        "arguments (a branch as np.where) traces") from e
    if len(out) != 3:
        raise ValueError(f"{what}: a homotopy gives a point (x', y', z'), got {len(out)} component(s)")
    return out[:2], keeps_z(out[2], what, "its homotopy")


class Homotopy(ManimAnimation):
    """Applies `homotopy(x, y, z, t)` to the points `mobject` starts from, `t` going from
    0 to 1 under the rate function. `apply_function_kwargs` are accepted and do nothing,
    as in the pinned release."""

    def __init__(self, homotopy, mobject, run_time=3, apply_function_kwargs: dict | None = None, *,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool = True,
                 introducer: bool = False, key: str | None = None):
        what = type(self).__name__
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self._map, self._plane_only = traced(homotopy, what)  # of x, y, t, z: params 0, 1, 2, 3
        self.homotopy = homotopy
        self.apply_function_kwargs = dict(apply_function_kwargs) if apply_function_kwargs is not None else {}
        unknown = sorted(set(self.apply_function_kwargs) - set(_APPLY_FUNCTION_KWARGS))
        if unknown:
            raise TypeError(f"{what}: apply_function_kwargs are VMobject.apply_function's keywords "
                            f"({', '.join(_APPLY_FUNCTION_KWARGS)}), not {', '.join(unknown)}")

    # Manim's handles after the map: carried with their anchors (`VMobject.apply_function`),
    # or recomputed by `make_smooth` (`SmoothedVectorizedHomotopy`, or a member that smooths
    # after applying functions).
    _smooth_handles = False

    def _check(self, compiler) -> None:
        check_depth(self, compiler, type(self).__name__, "its homotopy", reads_z=reads(self._map, 3),
                    plane_only=self._plane_only)
        refuse_lagged_glyphs(self, per_glyph_proved=False)  # after the checks the lag does not change

    def _set_up(self):
        # Manim's drawn members, in its order (the units a lag staggers), each with whether
        # its handles are smoothed after the map.
        what = type(self).__name__
        members = warped(self, self.mobject.family_members_with_points())
        self.__dict__["_staggered"] = members
        return [(m, self._smooth_handles or member_smooths(m, what)) for m in members]

    def _write_clips(self, compiler, interval) -> None:
        members = self._ready()
        n = len(members)
        for i, (member, smooth) in enumerate(members):
            def fn(p, x, y, i=i, member=member):  # the traced map, its time the member's alpha
                return point_map(self._map, member, x, y, {2: self.alpha(p, i, n)}, type(self).__name__)

            compiler.warp(member.node, fn, during=compiler.clock(self), smooth_handles=smooth)



__all__ = ["Homotopy"]
