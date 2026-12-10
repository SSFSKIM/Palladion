"""An arrow edited by its own `scale` in a Manim animation (C3 V5; V4's
`Arrow._scale_parts`): `GrowFromCenter`, `GrowFromEdge` (and `GrowFromPoint` from a
point given as numbers) and `Indicate` of an `Arrow`.

Manim's `Arrow.scale` scales the line and keeps the tips at their size, putting them back
at the line's ends; its stroke follows the line's length. Each of these animations is a
point-wise interpolation between the arrow and a copy of it edited by that `scale` (and
moved: a grower's start is put at its point). V4 gives, for each part (the line, the
tip, the start tip), the map of the screen's plane `z -> a z + c` (a, c complex, `c`'s
third value a move along OUT) that takes the part to the copy's part. The point-wise
blend of two similarity images of one part is, at every instant, one similarity:
`z -> ((1 - w) + w a) z + w c`, `w` the weight of the copy's end. So each part's node is
written directly, as `_direct.py` writes a map on a node: its translation
`T -> A (T - q) + M(q)` in the coordinates it is drawn in (`Frame`, `q` the origin), its
angle turned by `atan2(Im A, Re A)` about OUT, its scale in the plane times `|A|`; and its
stroke width blended between the two ends'. No morph node.

Where `A` passes through 0 (a grower's line at its start; a tip whose two ends differ by
a half turn, as a grower's start turns the tip of an arrow pointing right to point at
angle π, at the middle of its progress) the turn is `atan2(0, 0)`, 0, at scale 0: every
point of the part is at `M(q)`, Manim's point there, whatever the turn.

The copy is read from the arrow as the scene holds it, so an earlier or a parallel
animation that moves a part's node, an owner it is drawn inside, or the stroke is
refused (`check`): the arrow the animation starts from would not be that one.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.timeline.animation import Change

from . import _direct as D

_MOVES = ("translation", "angle", "scale", "rotation")


@dataclass(frozen=True)
class Part:
    """A part's node, its index among the arrow's family (Manim's lag order), the frame it
    is drawn in, its map to the copy's part (`a`, `c`) and the copy's stroke width."""

    node: object
    index: int
    count: int
    frame: D.Frame
    a: tuple
    c: tuple
    width: object


def parts(anim, arrow, copy) -> list[Part]:
    """Each part of `arrow` with its map to `copy`'s (`Arrow._scale_parts`), at the
    hand-over: refused where a part has no such map (only a point-wise blend draws it:
    a line that bends as it grows) or where its node is drawn inside another of the
    arrow's."""
    what = type(anim).__name__
    framed = {id(n): f for n, _, _, f in D.placed(arrow, what, None, turns=True, scales=True)}
    family = arrow.get_family()
    out = []
    for part, other, a, c in arrow._scale_parts(copy):
        if a is None:
            raise NotImplementedError(
                f"{what} of {arrow!r}: Manim blends {part!r} point by point into the copy its own `scale` makes, and "
                "that copy's part is no turn, scale and move of it (a line that bends as it grows, a point made a "
                "segment), so no transform of its node draws Manim's frames; no form here blends a part's points "
                "yet. Scale it by another factor, or fade the arrow in")
        frame = framed.get(id(part.node))
        if frame is None:
            raise NotImplementedError(f"{what} of {arrow!r}: {part!r} is drawn inside another node of the arrow, "
                                      "and each part moves by a map of its own here")
        index = next(i for i, m in enumerate(family) if m is part)
        out.append(Part(part.node, index, len(family), frame, tuple(a), tuple(c), other.get_stroke_width()))
    return out


def refuse_double_at_zero(anim, arrow) -> None:
    """Refuses a copy of a double arrow scaled by 0: Manim's second tip then finds the
    length of the point its line became 0 or a rounding, by its numbers, and on a
    rounding pulls the line out to its base (V4's `Arrow.scale`): which one Manim draws
    differs between machines, so no picture here is Manim's on all of them."""
    if arrow.has_tip() and arrow.has_start_tip():
        what = type(anim).__name__
        raise NotImplementedError(
            f"{what} of {arrow!r}: Manim's {what} starts from a copy of the double arrow scaled by 0, where its "
            "second tip finds the length of the point its line became 0 or a rounding of its numbers, and on a "
            "rounding pulls the line out to that tip's base: which of the two Manim draws differs between "
            "machines. Grow it with GrowArrow (which scales the tips with the line), or fade it in")


def changes(anim, made: list[Part], weight) -> list[Change]:
    """The changes of each part's node at progress `p`: `weight(p, index, count)` is the
    weight of the copy's end in Manim's blend (1 - progress where the copy is the start,
    the progress where it is the target)."""
    out = []
    for part in made:
        frame = part.frame
        q = frame.point([0.0, 0.0, 0.0])
        (re_a, im_a), c = part.a, part.c

        def similarity(p, part=part, re_a=re_a, im_a=im_a):
            w = weight(p, part.index, part.count)
            return w, 1 + w * (re_a - 1), w * im_a

        def translation(p, cur, c=c, q=q, frame=frame, similarity=similarity):
            w, re, im = similarity(p)
            moved = frame.point([w * c[0], w * c[1], w * c[2]])
            v = [cur[k] - q[k] for k in range(3)]
            return (re * v[0] - im * v[1] + moved[0], im * v[0] + re * v[1] + moved[1], v[2] + moved[2])

        def angle(p, cur, similarity=similarity):
            _, re, im = similarity(p)
            return (cur[0] + _atan2(im, re),)

        def scale(p, cur, similarity=similarity):
            _, re, im = similarity(p)
            h = _hypot(re, im)
            return (h * cur[0], h * cur[1], cur[2])

        def stroke_width(p, cur, part=part, similarity=similarity):
            w = similarity(p)[0]
            return ((1 - w) * cur[0] + w * (part.width * STROKE_WIDTH_UNIT),)

        out += [Change(part.node, "translation", translation), Change(part.node, "angle", angle, from_scene=True),
                Change(part.node, "scale", scale), Change(part.node, "stroke_width", stroke_width)]
    return out


def check(anim, compiler, made: list[Part]) -> None:
    """After emission: refused where an animation before `anim` or beside it moves a
    part's node or an owner it is drawn inside, or changes a part's stroke (and does not
    leave it as authored when `anim` starts), or where such a property follows an
    expression: the copy was read from the arrow as the scene holds it."""
    from palladion.mobject.membership import _is_root
    from palladion.mobject.values import fold, is_expr

    what = type(anim).__name__
    where = f" at {anim.site[0]}:{anim.site[1]}" if anim.site is not None else ""
    for part in made:
        n, own = part.node, True
        while n is not None and not _is_root(n):
            for prop in (*_MOVES, *(("stroke_width",) if own else ())):
                base = n.base(prop)
                base = tuple(base) if isinstance(base, tuple) else (base,)
                why = None
                if any(is_expr(fold(v)) for v in base):
                    why = f"its {prop} follows an expression"
                else:
                    others = [w for w in compiler.writers(n, prop) if w is not anim and not compiler.before(anim, w)]
                    beside = [w for w in others if not compiler.before(w, anim)]
                    if beside:
                        why = f"{type(beside[0]).__name__} changes its {prop} beside it"
                    elif others and compiler.held(n, prop, at=anim) != tuple(float(v) for v in base):
                        why = f"{type(others[-1]).__name__} changes its {prop} before it"
                if why is not None:
                    inside = "" if own else f", drawn inside {n.type_name} {n.key or ''}".rstrip()
                    raise NotImplementedError(
                        f"{what}{where} of {anim.mobjects[0]!r}: Manim's {what} edits a copy of the arrow with the "
                        f"arrow's own `scale` (its tips keep their size), read here from the arrow as the scene "
                        f"holds it, "
                        f"and the node of {part.node.type_name}{inside}: {why}, so the arrow the animation starts "
                        f"from is not that one. Play {what} before that change, or build the arrow where it is to be")
            n, own = n.parent, False


def _atan2(y, x):
    if isinstance(y, Expr) or isinstance(x, Expr):
        return X.arctan2(y, x)
    return math.atan2(float(y), float(x))


def _hypot(x, y):
    if isinstance(x, Expr) or isinstance(y, Expr):
        return X.sqrt(x * x + y * y)
    return math.hypot(float(x), float(y))
