"""A value that comes after another as a mass on a spring does: hair and cloth behind the head that carries them."""

from __future__ import annotations

import math

import numpy as np

from palladion.expr import lift, where

#: Nearer to its target than this, and as slow a second, it stands on it: a still frame is then one frame, kept.
SETTLED = 1e-7


def over(seconds: float, frequency: float, damping_ratio: float) -> np.ndarray:
    """What `seconds` do to how far a spring is from its target and how fast it goes, as a 2 x 2 matrix: the exact motion,
    so a step of any length is stable. `frequency` in Hz; `damping_ratio` 1 comes to rest without passing the target, .3
    passes it a few times."""
    if not frequency > 0 or damping_ratio < 0:
        raise ValueError(f"a spring has a frequency above 0 and a damping ratio of 0 or more, not {frequency} and {damping_ratio}")
    w, z, t = 2 * math.pi * frequency, damping_ratio, seconds
    if z < 1:
        q = w * math.sqrt(1 - z * z)
        c, s = math.cos(q * t), math.sin(q * t) / q
    elif z == 1:
        c, s = 1.0, t
    else:
        q = w * math.sqrt(z * z - 1)
        c, s = math.cosh(q * t), math.sinh(q * t) / q
    return math.exp(-z * w * t) * np.array([[c + z * w * s, s], [-w * w * s, c - z * w * s]])


def following(target, *, frequency: float, damping_ratio: float, dt: float):
    """A step for a tracker's two components, the place and the speed: `late.step("value", following(x, ...), during=...)`,
    `dt` the scene's frame in seconds."""
    (a, b), (c, d) = (tuple(map(float, row)) for row in over(dt, frequency, damping_ratio))
    target = lift(target)

    def step(s):
        off, speed = s.value[0] - target, s.value[1]
        off, speed = a * off + b * speed, c * off + d * speed
        rest = (abs(off) < SETTLED) & (abs(speed) < SETTLED)
        return where(rest, target, target + off), where(rest, 0.0, speed)

    return step
