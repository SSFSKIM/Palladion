"""A part of one figure on a part of another: a head on somebody's shoulder, two back to back.

A thing has a face that stays where it is on it; a body is round, moves, and may lean on whom leans on it. So what is between two of them is a line that is found anew on every frame
(`between`): of the ways in which the two parts lie to each other the one in which most is between them or, where they are in each other, the least of both is over it. It parts them wherever
they are, so nobody goes into anybody, and where both are round it goes through the place where they touch but for a small part of how round they are.

**Who goes by whom.** One who leans on somebody that leans on nobody goes by where that one then is. Two who say it of each other can't both do so. Where it is the same two parts, two backs,
the line is that between them as they would stand without each other, in the middle, and both come to it. Where it is others, his head on her shoulder and hers on his head, he goes by her as she
would be without him, whose part is nearer to the hips and moves the least by it, and she by him as he is (`Rests._by_itself_first`)."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple, Sequence

from palladion import expr as X

#: From which ways the one that parts two bodies is found, turned from that between their middles; and by how much of their size another may part them worse and still counts.
WAYS = tuple(math.radians(a) for a in (-66, -44, -22, 0, 22, 44, 66))
AS_WELL = .12


class Body(NamedTuple):
    """Joints of another figure, whose drawings something rests on. `toward`: as a thing's side has it."""

    figure: object
    joints: tuple[str, ...]
    toward: int = 1
    way: tuple = (0.0, 0.0)


def between(mine: Sequence[tuple], theirs: Sequence[tuple], size: float, part: float | X.Expr = 0.0) -> tuple[tuple, tuple]:
    """What parts two parts: a place on it, and the way from it to `mine`. `part`: how much of what is between them the others come toward me, to where it is."""
    middle = lambda them: tuple(sum((p[k] for p in them[1:]), them[0][k]) / len(them) for k in (0, 1))  # noqa: E731
    a, b = middle(mine), middle(theirs)
    x, y = a[0] - b[0], a[1] - b[1]
    long = X.sqrt(x * x + y * y + 1e-12)
    x, y = x / long, y / long
    ways = [(math.cos(t) * x - math.sin(t) * y, math.sin(t) * x + math.cos(t) * y) for t in WAYS]
    apart = [least(mine, w) + least(theirs, (-w[0], -w[1])) for w in ways]
    most = apart[0]
    for v in apart[1:]:
        most = X.maximum(most, v)
    counts = [near * near for v in apart for near in [X.maximum(1.0 + (v - most) / (AS_WELL * size), 0.0)]]
    x, y = (sum((c * w[k] for c, w in zip(counts[1:], ways[1:])), counts[0] * ways[0][k]) for k in (0, 1))
    long = X.sqrt(x * x + y * y + 1e-12)
    out = x / long, y / long
    ends, begins = -least(theirs, (-out[0], -out[1])), least(mine, out)
    high = ends + part * (begins - ends)
    aside = .5 * ((a[0] + b[0]) * -out[1] + (a[1] + b[1]) * out[0])
    return (out[0] * high - out[1] * aside, out[1] * high + out[0] * aside), out


def least(places: Sequence[tuple], way: tuple):
    """How far the nearest of some places is, a way."""
    got = None
    for p in places:
        v = p[0] * way[0] + p[1] * way[1]
        got = v if got is None else X.minimum(got, v)
    return got


def leans_on(figure, other, but: Callable = lambda body: False, seen: frozenset = frozenset()) -> bool:
    """Whether a figure goes, by what it leans on, by where another is."""
    them = [f.figure for f in figure._faces.values() if isinstance(f, Body) and not but(f)]
    return any(f is other or id(f) not in seen and leans_on(f, other, seen=seen | {id(f)}) for f in them)


__all__ = ["Body", "between", "leans_on"]
