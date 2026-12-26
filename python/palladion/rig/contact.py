"""What touches a figure: limbs and other things as capsules, and how a bone or a chain keeps off them.

**A bone kept to one side** (`beside`) is a formula of what it is given and has no memory: a skirt's front before the thigh, a sleeve over a
wrist. **What falls on something and lies there** has a memory, and is worked out in steps (`landing`)."""

from __future__ import annotations

import math
from typing import NamedTuple

from palladion import expr as X


class Capsule(NamedTuple):
    """A limb, a head, a table's edge: two ends and how thick it is there; numbers or expressions, in one space with what touches it."""

    a: tuple
    b: tuple
    ra: object
    rb: object


def _least(bx, by, long, x, y, r, m) -> tuple:
    """How far to either side of the way to a ball a bone from (`bx`, `by`) has to go to pass it, and whether it gets there."""
    dx, dy = x - bx, y - by
    d = m.sqrt(dx * dx + dy * dy + 1e-18)
    r = m.minimum(r, d)  # from inside it the bone goes straight out of its way, and nothing jumps as its root comes in
    by_side = m.arcsin(m.minimum(r / d, 1.0))
    by_tip = m.arccos(m.clip((d * d + long * long - r * r) / (2 * d * long), -1.0, 1.0))
    return m.where(d * d - r * r <= long * long, by_side, by_tip), d < long + r, dx, dy


def beside(at, angle, long, body: Capsule, side: int, thick=0.0, m=X):
    """The way (radians) of a bone `long` from the place `at` that would go by `angle`, turned so far to its `side`, 1 against the clock and -1 with it, that it
    and what is drawn `thick` to that side of it clear the capsule. Where it is clear already it goes as it would. The body is before it: less than a half
    turn from its way. `m`: with what it is worked out, expressions or numbers (`numpy`)."""
    s, (bx, by), out = float(side), at, angle

    def past(limit, there) -> None:
        nonlocal out
        off = limit - angle
        off = off - math.tau * m.floor(off / math.tau + .5)  # the nearer way round
        out = m.where(there & (s * off > s * (out - angle)), angle + off, out)

    for (x, y), r in ((body.a, body.ra), (body.b, body.rb)):
        half, there, dx, dy = _least(bx, by, long, x, y, r + thick, m)
        past(m.arctan2(dy, dx) + s * half, there)
    # Its tip against the straight side between the two ends.
    ux, uy = body.b[0] - body.a[0], body.b[1] - body.a[1]
    size = m.sqrt(ux * ux + uy * uy + 1e-18)
    ux, uy = ux / size, uy / size
    along, high = (bx - body.a[0]) * ux + (by - body.a[1]) * uy, (by - body.a[1]) * ux - (bx - body.a[0]) * uy
    r = thick + body.ra + (body.rb - body.ra) * m.clip(along / size, 0.0, 1.0)
    left = m.where(high >= 0, 1.0, -1.0)
    v = left * (m.minimum(r, abs(high)) - abs(high)) / long
    lean = m.arcsin(m.clip(v, -1.0, 1.0))
    turn = m.where(left * s > 0, lean, math.pi - lean)
    tip = along + long * m.cos(turn)
    past(m.arctan2(uy, ux) + turn, (abs(v) <= 1.0) & (tip >= 0) & (tip <= size))
    return out
