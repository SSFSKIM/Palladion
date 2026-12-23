"""Changes written directly, per node and property (C3 V5; AD7), for the animations whose
arithmetic the recorded chain (`recorded.py`) cannot hold: a turn composed with a scale
of 0 (`SpinInFromNothing`), a move along an arc (`CyclicReplace`), a turn out of the
plane (`Rotate` and `Rotating` about another axis).

Each is Manim's map of a point at a progress, an affine map of the points, written as
the node's translation, angle, scale or rotation from their values when the animation
starts and from reads captured then (the about-point, a mobject's centre). A node holds
`T · R · Rz(angle) · S` (the evaluator's `local_transform`): a map `x -> M x + c - M c`
of the scene, `M` a turn times a factor, is `T -> c + M (T - c)` with the turn on `R`
(or on `angle` about OUT) and the factor on `S`, `c` and any vector taken into the
coordinates the node is drawn in (`Frame`: a member under an owner is drawn in its
owner's, read as the kernel reads them for a member's `.animate`).

What these read (the family, the drawn members a lag staggers, the pivot as a captured
read: an expression taken when the animation starts) is set up at the hand-over
(`_base.HandOver`).
"""

from __future__ import annotations

import contextlib
import contextvars

from palladion import expr as X
from palladion.mobject.frame import add
from palladion.mobject.lag import is_typeset, lag_units

# The nodes drawn inside an owner that the hand-over being set up framed (`framing`).
_FRAMING: contextvars.ContextVar = contextvars.ContextVar("framing", default=None)


class Frame:
    """The coordinates a node is drawn in, as they stand when the animation starts: the
    identity at the scene's root; for a member drawn inside an owner's node, the frame
    `y -> W y + t` the kernel's lowering reads for a member's `.animate` (`member_frame`):
    `W` the linear part of its parent's world transform, `t` its world translation less
    `W` times its own (what the engine places before the node's own transform, a glyph's
    origin or an item's slot, included), both captured reads.

    A direct form writes a scene map `x -> c + M (x - c) + v` on such a node as the same
    map in these coordinates, which holds where `M` commutes with `W`: always for a move
    and a uniform scale, for a turn about OUT where every owner above is turned only
    about OUT and scaled evenly in its plane (checked on the bases by `member_frame`; the
    compile refuses a clip that breaks it beside or before the turn, `Change.from_scene`),
    and for a turn about another axis only where nothing above turns at all and every scale is
    even (`_only_laid_out` on the bases, `uncollapsed` for the clips)."""

    def __init__(self, read=None):
        self.W, self._t = (None, None) if read is None else read

    def vector(self, v) -> list:
        """A scene vector in these coordinates: `W^-1 v`."""
        if self.W is None:
            return list(v)
        from palladion.mobject.lowering import _solve  # the lowering's inverse (its private piece)

        return _solve(self.W, list(v))

    def point(self, p) -> list:
        """A scene point in these coordinates: `W^-1 (p - t)`."""
        if self.W is None:
            return list(p)
        t = self._t()
        return self.vector([add(p[i], -t[i]) for i in range(3)])


ROOT = Frame()


def member_frame(node, captured: bool, what: str, subject, **checks):
    """The kernel's reading of a member's frame (`lowering.member_frame`, what a member's
    `.animate` reads), validated as the lowering validates it."""
    from palladion.mobject.lowering import member_frame as kernel

    return kernel(node, captured, what, subject, **checks)


def _framed(node, handle, what: str, turns: bool, tilts: bool) -> Frame:
    """The frame of `node` (`member_frame`, captured when the animation starts), where a
    direct form's map can be written there; refused as the kernel refuses a member's
    `.animate`, and beyond it where the compile cannot weigh the map yet (a turn out of
    the plane, but of an item of upright containers) or this package cannot prove it keeps
    a member on an in-world card."""
    from palladion.mobject.embed import _card_above, _draws_flat

    read = member_frame(node, True, what, handle, turns=turns)
    if read is None:
        return ROOT
    framed = _FRAMING.get()
    if framed is not None:
        framed.append((node, handle, tilts))
    if tilts and not _only_laid_out(node):
        raise NotImplementedError(
            f"{what} turns {handle!r} out of the plane, drawn inside {node.parent.type_name}: through the owner's "
            "transform the turn is taken into the owner's coordinates as they stand when it starts, which holds only "
            "while nothing stretches the owner unevenly, even in depth alone, before or beside it, and the compile "
            "does not weigh that for a turn out of the plane yet: no form here turns a member out of the plane; "
            "turn the owner, or turn the member before the timeline; an item of a Flex or Grid that is not turned "
            "itself does turn")
    card = _card_above(node)
    if card is not None and _draws_flat(node):
        raise NotImplementedError(f"{what} moves {handle!r}, drawn on the in-world plane of "
                                  f"{card.type_name} {card.key or ''}".rstrip()
                                  + ": this form does not move a member of an in-world card, even about pivots given "
                                    "as numbers (its map varies with progress and is not checked against the plane, "
                                    "which draws what it holds flat, so a depth off it would not be drawn); animate "
                                    "the card, or move the member with `.animate` by vectors and about points given "
                                    "as numbers")
    return Frame(read)


def _only_laid_out(node) -> bool:
    """Whether nothing above `node` but layout containers draws it, none turned or stretched as
    authored: a turn about any axis of the scene is then the same turn in its coordinates."""
    from palladion.mobject.membership import _OWNER, _is_root
    from palladion.mobject.values import fold, is_expr

    n = node.parent
    while n is not None and not _is_root(n):
        turn = [fold(c) for c in (*n.current("rotation")[:3], n.current("angle"))]
        size = [fold(c) for c in n.current("scale")]
        if not getattr(getattr(n, _OWNER, None), "LAYS_OUT", False) or any(map(is_expr, (*turn, *size))) \
                or any(turn) or not size[0] == size[1] == size[2] > 0:
            return False
        n = n.parent
    return True


@contextlib.contextmanager
def framing():
    """Collects `(node, handle, tilts)` of each member framed inside an owner while an
    animation is set up at the hand-over (`HandOver._prepare`)."""
    framed: list = []
    token = _FRAMING.set(framed)
    try:
        yield framed
    finally:
        _FRAMING.reset(token)


def uncollapsed(anim, compiler) -> None:
    """After emission, for each member `anim` writes in an owner's coordinates (its
    `Frame`, read when it starts): refused where an owner it is drawn inside holds a scale
    of 0 when it starts (left by a clip before it), or where a clip beside it on such an
    owner's scale starts or ends at 0 or changes sign (`Compiler.beside`), as the kernel
    refuses a member's `.animate` there. Through a map of scale 0 the change has no
    measure in the member's coordinates, and the timeline does not order its start
    against that instant."""
    from palladion.mobject.membership import _is_root

    what = type(anim).__name__
    where = f" at {anim.site[0]}:{anim.site[1]}" if anim.site is not None else ""
    for node, handle, tilts in anim.__dict__.get("_framed", ()):
        n = node.parent
        while n is not None and not _is_root(n):
            inside = f"{n.type_name} {n.key or ''}".rstrip()
            for w in (w for prop in ("angle", "rotation", "scale") for w in compiler.writers(n, prop)) if tilts else ():
                if w is not anim and not compiler.before(anim, w):
                    raise NotImplementedError(
                        f"{what}{where} turns {handle!r} out of the plane inside {inside}, which {type(w).__name__} "
                        "turns or sizes before it or beside it: the turn is written in the container's coordinates "
                        "as authored. Turn the item first, or turn the container whole")
            held = compiler.held(n, "scale", at=anim)
            if held is not None and any(c == 0 for c in held):
                raise NotImplementedError(
                    f"{what}{where} moves {handle!r} inside {inside}, collapsed to a scale of 0 before it: through "
                    "that map the move has no measure in the member's coordinates. Play it before the collapse, or "
                    "animate the owner")
            for by, start, end in compiler.beside(n, "scale", at=anim):
                zero = any(x is not None and any(c == 0 for c in x) for x in (start, end))
                flips = start is not None and end is not None and any((a < 0) != (b < 0)
                                                                      for a, b in zip(start, end, strict=True))
                if zero or flips:
                    names = ", ".join(type(w).__name__ + (f" {w.key!r}" if getattr(w, "key", None) else "")
                                      for w in by)
                    raise NotImplementedError(
                        f"{what}{where} moves {handle!r} inside {inside}, and a clip beside it may collapse that "
                        f"owner to a scale of 0: {names} takes its scale from {_fmt(start)} to {_fmt(end)}. The move "
                        "is taken into the owner's coordinates as they stand when it starts, and through a map of "
                        "scale 0 it has no measure there; the timeline does not order its start against that "
                        "instant. Play it before or after that clip (in a Sequential), or animate the owner")
            n = n.parent


def owner_moving(compiler, node, anim):
    """After emission, the first owner above `node` (drawn inside it) whose transform can
    change while `anim` plays, as `(owner node, what changes it)`, else None: a writer of
    its translation, angle, scale or rotation the timeline orders neither before nor
    after `anim`, or such a property that follows an expression. A writer of its paint
    alone moves nothing (what `may_change_during`, the pre-filter, also counts)."""
    from palladion.mobject.membership import _is_root
    from palladion.mobject.values import fold, is_expr

    n = node.parent
    while n is not None and not _is_root(n):
        for prop in ("translation", "angle", "scale", "rotation"):
            for w in compiler.writers(n, prop):
                if w is not anim and not compiler.before(w, anim) and not compiler.before(anim, w):
                    return n, type(w).__name__
            base = n.base(prop)
            if any(is_expr(fold(c)) for c in (base if isinstance(base, tuple) else (base,))):
                return n, f"its {prop}, which follows an expression"
        n = n.parent
    return None


def _fmt(components) -> str:
    return "?" if components is None else "(" + ", ".join(f"{c:g}" for c in components) + ")"


def placed(handle, what: str, members=None, *, turns: bool = False, tilts: bool = False) -> list[tuple]:
    """`(node, index, count, frame)` of each node a map of `handle`'s family moves: each
    node no other node of the family draws, at the scene's root (or still to be put
    there) or drawn inside an owner (its `Frame`, where the map can be written there:
    `turns` about OUT, `tilts` out of the plane); one drawn inside
    another of the family moves with it. Under a lag, `members` are what it goes over
    (`drawn`, asked at the hand-over), and each node is one of them, at its index; one text's
    letters move apart from the node that holds them."""
    from palladion.mobject.handle import family_nodes
    from palladion.mobject.membership import _is_root

    nodes = family_nodes([handle] if members is None or not is_typeset(handle) else members, what)
    ids = {id(n) for n in nodes}
    top = []
    for n in nodes:
        p = n.parent
        while p is not None and not _is_root(p) and id(p) not in ids:
            p = p.parent
        if p is None or _is_root(p):  # no other node of the family draws it
            top.append((n, _framed(n, handle, what, turns, tilts)))
    if members is None:
        return [(n, 0, 1, f) for n, f in top]
    index = {id(m.node): i for i, m in enumerate(members) if m.node is not None}
    roots = {id(n) for n, _ in top}
    if len(members) > 1 and (len(index) != len(members) or roots != set(index)):
        raise NotImplementedError(f"{what}(lag_ratio=...) staggers the drawn members of {handle!r}, which a node of it "
                                  "carries as one: one transform cannot stagger what it carries; write it without a "
                                  "lag_ratio, or stagger animations of its own members")
    return [(n, index.get(id(n), 0), len(members), f) for n, f in top]


def own_scale(handle, what: str, how: str, *, grows: bool = False, by_parts: bool = False) -> bool:
    """Refuses, at the hand-over, an animation whose Manim counterpart edits `handle` with
    its own `scale` (`how`: where Manim calls it) when that `scale` is not known to be the
    plain map of its points (the kernel's `scales_plainly`: one of its own plain
    definitions): Manim's points are then not known to be one transform of its nodes, and
    no form here carries them until the morphs. `grows`: the animation grows its subject
    from nothing, and `GrowArrow`, which builds, grows an arrow from its start.

    `by_parts`: the caller draws a `scale` that maps each part by a similarity of its own
    (`_arrow.py`, for the mark `scales_by_parts`, an `Arrow`'s): True where the subject's
    `scale` carries that mark (and the caller writes that form), False where it is plain."""
    from palladion.mobject.animate import scales_plainly

    if scales_plainly(handle):
        return False
    if by_parts and scales_by_parts(handle):
        return True
    also = (" To grow an arrow from its start instead, `GrowArrow` builds (it scales the tips with the line, as "
            "Manim's `scale_tips=True` does).") if grows else ""
    raise NotImplementedError(f"{what} of {handle!r}: Manim's {what} {how} with the subject's own `scale`, and "
                              f"{handle!r}'s `scale` is not known to be plain (its class overrides the kernel's, and "
                              f"an override may keep a part at its size or set its style, as an arrow's keeps its "
                              f"tips), so Manim's points are not known to be one transform of its nodes. No form here "
                              f"carries that yet: the morph to a copy edited by that `scale` will (V5's morph forms, "
                              f"M3).{also}")


def scales_by_parts(handle) -> bool:
    """Whether `handle`'s own `scale` carries the mark of a scale that maps each of its
    parts by a similarity of its own (`Arrow.scale.scales_by_parts`, V4's: the line scaled,
    the tips kept at their size), with the parts' maps to a copy it edits
    (`_scaled_copy`, `_scale_parts`). A subclass that overrides `scale` loses it."""
    return bool(getattr(getattr(type(handle), "scale", None), "scales_by_parts", False))


def drawn(handle, lag_ratio) -> list | None:
    """The members a lag starts one after another (`mobject.lag`), or None without a lag."""
    return lag_units(handle) if lag_ratio else None


def captured_point(chain, handle, direction):
    """`handle`'s critical point toward `direction` (its centre for ORIGIN) as the chain
    reads it: the box when the animation starts, captured (AD7), with the chain's edits."""
    return [c for c in chain._views.view(handle).get_critical_point(direction)]


def turn_matrix(axis, phi) -> list[list]:
    """The turn by `phi` (an expression) about the unit `axis`, Rodrigues' formula: Manim's
    `rotation_matrix(phi, axis)`."""
    c, s = X.cos(phi), X.sin(phi)
    k = 1.0 - c
    x, y, z = (float(a) for a in axis)

    def term(i, j):
        u = (x, y, z)
        if i == j and u[i] * u[i] == 1:
            return 1.0
        out = k * (u[i] * u[j]) if u[i] * u[j] else 0.0
        if i == j:
            return add(c, out)
        w = {(0, 1): -z, (1, 0): z, (0, 2): y, (2, 0): -y, (1, 2): -x, (2, 1): x}[(i, j)]
        return add(out, s * w if w else 0.0)

    return [[term(i, j) for j in range(3)] for i in range(3)]


def about(M, cur, centre, factor=1.0) -> tuple:
    """`T -> T + (factor · M - I)(T - centre)`, which is `centre + factor · M (T - centre)`
    and gives `T` exactly where `factor · M` is the identity."""
    d = [add(cur[i], -centre[i]) if not _zero(centre[i]) else cur[i] for i in range(3)]
    out = []
    for i in range(3):
        acc = cur[i]
        for j in range(3):
            m = M[i][j]
            fm = m if _zero(m) or _one(factor) else factor * m
            coeff = add(fm, -1.0) if i == j else fm
            if not _zero(coeff):
                acc = add(acc, coeff * d[j])
        out.append(acc)
    return tuple(out)


def compose(q, cur) -> tuple:
    """The quaternion `q ⊗ cur` (x, y, z, w): the turn `cur`, then `q`."""
    qx, qy, qz, qw = q
    cx, cy, cz, cw = cur

    def dot(*pairs):
        acc = 0.0
        for a, b in pairs:
            if not (_zero(a) or _zero(b)):
                acc = add(acc, a * b)
        return acc

    return (dot((qw, cx), (qx, cw), (qy, cz), (_neg(qz), cy)),
            dot((qw, cy), (qy, cw), (qz, cx), (_neg(qx), cz)),
            dot((qw, cz), (qz, cw), (qx, cy), (_neg(qy), cx)),
            dot((qw, cw), (_neg(qx), cx), (_neg(qy), cy), (_neg(qz), cz)))


def _neg(v):
    return 0.0 if _zero(v) else -1.0 * v


def _zero(v) -> bool:
    return isinstance(v, (int, float)) and v == 0


def _one(v) -> bool:
    return isinstance(v, (int, float)) and v == 1


__all__ = ["Frame", "ROOT", "own_scale", "scales_by_parts", "placed", "drawn", "captured_point", "turn_matrix", "about",
           "compose"]
