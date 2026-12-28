"""Manim's `ComplexHomotopy`, `SmoothedVectorizedHomotopy` and `ApplyWave` as warps (C3
V5, M4; AD8), on `Homotopy`'s form (`movement_warp.py`): one warp clip per drawn member,
its map the function traced once, its time the member's progress.

Ported from `manim/animation/movement.py` and `manim/animation/indication.py` of Manim CE
0.20.1 (MIT; licences and what changed in NOTICE.md beside this file).

- `ComplexHomotopy(complex_homotopy, mobject)`: Manim applies `complex_homotopy(complex(x,
  y), t)` and keeps the point's `z`. The function is traced on a complex value whose parts
  are expressions (`_complex.py`), its time a real one of the same kind.
- `SmoothedVectorizedHomotopy`: the pinned release raises `NameError` at its first frame
  (its module imports `VMobject` for type checking only, `movement.py:118`); this is the
  class as written (the coverage table's `better` row): the homotopy, then Manim's
  `make_smooth` of each member's handles at every frame, the warp's `smooth_handles`.
- `ApplyWave`: Manim's homotopy of the wave, its width the subject's left and right as
  it stands when the animation starts (Manim reads them in its constructor, which a
  script calls just before the play), its wave the branches of Manim's `wave` written as
  a choice over the phases. `wave_func` is traced (a rate function of the vocabulary
  traces). A direction out of the plane is refused, as a homotopy that moves z is.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.rate import smooth

from ._base import ManimAnimation
from ._complex import Traced, traced_complex
from ._warp import bind, zero
from .movement_warp import Homotopy, traced


class ComplexHomotopy(Homotopy):
    """Applies `complex_homotopy(z, t)` to each point `z = x + yi` of `mobject`, `t`
    going from 0 to 1 under the rate function."""

    def __init__(self, complex_homotopy, mobject, **kwargs):
        if not callable(complex_homotopy):
            raise TypeError(f"{type(self).__name__}: the homotopy is a function (z, t) -> w of a complex z, not "
                            f"{type(complex_homotopy).__name__}")

        def homotopy(x, y, z, t):
            w = traced_complex(complex_homotopy, Traced(x, y), Traced(t))
            return (w[0], w[1], z)

        super().__init__(homotopy, mobject, **kwargs)
        self.complex_homotopy = complex_homotopy


class SmoothedVectorizedHomotopy(Homotopy):
    """`Homotopy`, then Manim's `make_smooth` of each member at every frame: the handles
    recomputed from the mapped anchors (Manim's pinned class raises before its first
    frame; this is what it is written to do)."""

    _smooth_handles = True


def _wave(t, wave, ripples: int):
    """Manim's `ApplyWave.wave` (indication.py) of an expression `t`: its branches on the
    phase as a choice, operation for operation. `wave` is the traced `wave_func` (of param
    0), bound at each argument: the author's function runs once."""
    def wave_func(u):
        return bind((wave,), {0: u})[0]

    t = 1 - t
    phases = ripples * 2
    phase = X.floor(t * phases)
    first = wave_func(t * phases)
    last = (1 - wave_func((t - (phases - 1) / phases) * phases)) * (2 * (ripples % 2) - 1)
    value = X.where(phase <= 0, first, last)
    if phases > 2:  # the longer phases between
        k = X.floor((phase - 1) / 2)
        middle = (1 - 2 * wave_func((t - (2 * k + 1) / phases) * ripples)) * (1 - 2 * X.mod(k, 2))
        value = X.where((phase >= 1) & (phase <= phases - 2), middle, value)
    return X.where((t >= 1) | (t <= 0), 0.0, value)


def _unit(direction, what: str) -> tuple:
    """Manim's `normalize(direction)` in the plane: numbers as numpy computes them, else
    expressions (a zero direction nudges nothing); a z that is not 0 is refused."""
    d = list(np.asarray(direction, dtype=object).reshape(-1))
    if len(d) == 2:
        d.append(0.0)
    if len(d) != 3:
        raise ValueError(f"{what}: direction is a vector of 3 numbers, not {direction!r}")
    if not zero(d[2]):
        raise NotImplementedError(f"{what}: a direction out of the plane ({direction!r}) moves z; a node's warp maps "
                                  "the two coordinates of its plane")
    if not any(isinstance(c, X.Expr) for c in d):
        v = np.asarray(d, dtype=float)
        norm = np.linalg.norm(v)
        u = v / norm if norm > 0 else np.zeros(3)
        return float(u[0]), float(u[1])
    norm = X.sqrt(d[0] * d[0] + d[1] * d[1])
    return X.where(norm > 0, d[0] / norm, 0.0), X.where(norm > 0, d[1] / norm, 0.0)


class ApplyWave(Homotopy):
    """Sends a wave through `mobject` along `direction`, distorting it on the way: each
    point is nudged by up to `amplitude`, over `time_width` of the subject's width, in
    `ripples` ripples shaped by `wave_func`.

    A difference from Manim: the subject's left and right are read when the animation
    starts, where Manim reads them in the constructor (`indication.py:412`). A script
    constructs it just before its play, so the two agree unless the subject moves between
    the two instants (an `ApplyWave` built before a `Succession` whose earlier member moves
    it)."""

    def __init__(self, mobject, direction=(0.0, 1.0, 0.0), amplitude: float = 0.2, wave_func=smooth,
                 time_width: float = 1, ripples: int = 1, run_time: float = 2, *, rate_func=smooth,
                 lag_ratio: float = 0.0, reverse_rate_function: bool = False, name: str | None = None,
                 remover: bool = False, suspend_mobject_updating: bool | None = None, introducer: bool = False,
                 key: str | None = None):
        what = type(self).__name__
        ManimAnimation.__init__(self, mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                                reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                                suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        ux, uy = _unit(direction, what)
        self.vect = (amplitude * ux, amplitude * uy, 0.0)
        if isinstance(ripples, bool) or not isinstance(ripples, (int, np.integer)) or ripples < 1:
            raise ValueError(f"{what}: ripples is a whole number of at least 1 (the wave's phases are a choice "
                             f"among them), not {ripples!r}")
        try:
            self._wave = X.lift(wave_func(X.param(0)))
        except Exception as e:
            raise TypeError(f"{what}: its wave_func cannot be traced into the warp's map, so it is refused rather "
                            f"than sampled: {str(e).rstrip('.')}. A rate function of palladion.rate traces") from e
        self.direction, self.amplitude, self.wave_func = direction, amplitude, wave_func
        self.time_width, self.ripples = time_width, int(ripples)
        self.apply_function_kwargs = {}

    def _homotopy(self, span):
        """Manim's homotopy of the wave over the width `span` = (x_min, x_max)."""
        x_min, x_max = span
        vect, tw = self.vect, self.time_width

        def homotopy(x, y, z, t):
            upper = t * (1 + tw)  # interpolate(0, 1 + time_width, t)
            lower = upper - tw
            relative_x = (x - x_min) / (x_max - x_min)
            wave_phase = (relative_x - lower) / (upper - lower)
            w = _wave(wave_phase, self._wave, self.ripples)
            return (x + w * vect[0], y + w * vect[1], z)

        return homotopy

    def _passes(self) -> bool:
        """Whether the wave has passed over all of its subject at its end, or not come to it: how each member's clock ends."""
        last = {float(self.rate_func(1.0 + k * self.lag_ratio)) for k in range(max(len(self.mobject.family_members_with_points()), 1))}
        return isinstance(self.time_width, (int, float)) and self.time_width > 0 and not any(1e-9 < t < 1 - 1e-9 for t in last)

    def _set_up(self):
        from palladion.mobject import at_start

        start = at_start(self.mobject)  # the width as it stands when the animation starts
        vars(self)["homotopy"] = self._homotopy((start.get_left()[0], start.get_right()[0]))
        self._map, self._plane_only = traced(self.homotopy, type(self).__name__)
        return super()._set_up()


__all__ = ["ApplyWave", "ComplexHomotopy", "SmoothedVectorizedHomotopy"]
