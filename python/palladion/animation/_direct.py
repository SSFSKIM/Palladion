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

import numpy as np

from palladion import expr as X
from palladion.mobject.frame import add


class Frame:
    """The coordinates a node is drawn in, as they stand when the animation starts: the
    identity at the scene's root; for a member drawn inside an owner's node, the frame
    `y -> W y + t` the kernel's lowering reads for a member's `.animate` (`member_frame`):
    `W` the linear part of its parent's world transform, `t` its world translation less
    `W` times its own (what the engine places before the node's own transform, a glyph's
    origin, included), both captured reads.

    A direct form writes a scene map `x -> c + M (x - c) + v` on such a node as the same
    map in these coordinates, which holds where `M` commutes with `W`: always for a move
    and a uniform scale, for a turn about OUT where every owner above is turned only
    about OUT and scaled evenly in its plane (checked on the bases by `member_frame`; the
    compile refuses a clip that breaks it beside or before the turn, `Change.from_scene`)."""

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


# -- the kernel's reading of a member's frame ---------------------------------------------
# `member_frame` is the lowering's (V3's `t6-member-frame.patch`, which `_member_changes`
# calls too). Until it is on the base, the same function stands here, written from the
# lowering's private pieces: this is the one place this package reads them for frames.

def _member_frame(node, captured: bool, what: str, subject, *, turns: bool = False, sizes: bool = False,
                  stretches: bool = False):
    """`lowering.member_frame`, as the patch writes it, but for its depth check (a map
    given whole, which no direct form is): `None` at the scene's root, else `(W, t)` (`t`
    a function, read once), validated as the lowering validates a member's `.animate`
    (no owner, a layout item turned or sized, a chain that would shear the turn or
    stretch, a collapsed owner, the node's own quaternion under a turn)."""
    from palladion.mobject.lowering import (_TOL, _chain, _dot, _layout_owner, _not_turned, _owner_attr,
                                            _plane_turn_only, _world_linear)
    from palladion.mobject.membership import _is_root
    from palladion.mobject.values import fold, is_expr

    def unturned_by_itself():
        q = [fold(c) for c in node.base("rotation")]
        if any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
            raise NotImplementedError(f"{what} turns {subject!r} about the scene's OUT, whose node is turned by "
                                      "its own `rotation`: its `angle` turns it about its own axis, not the scene's, "
                                      "and a turn about the scene's axis is not available for it yet")

    if node.parent is None or _is_root(node.parent):
        if turns:
            unturned_by_itself()
        return None
    chain = _chain(node)
    if any(getattr(n, _owner_attr(), None) is None for n in chain):
        raise NotImplementedError(f"{what} moves {subject!r}, whose node is drawn inside another's "
                                  f"({node.parent.type_name}), which no owner stands for: a move in the scene's "
                                  "coordinates through its transform is not available yet; animate the owner, or move "
                                  "the part before the timeline")
    if isinstance(getattr(node.parent, _owner_attr(), None), _layout_owner()):
        if turns or sizes or stretches:
            raise NotImplementedError(f"{what} turns or sizes {subject!r}, an item of a layout container: only a "
                                      "move is available, as a turn or scale about the item's own centre needs its "
                                      "slot, which the layout places at build; turn or size it before the timeline, "
                                      "or animate the container")
    elif turns:
        for n in chain:
            if not _plane_turn_only(n):
                raise NotImplementedError(
                    f"{what} turns {subject!r}, drawn inside {getattr(n, _owner_attr())!r}, which is stretched "
                    "unevenly or turned out of the plane: through its transform the turn is a shear, which the "
                    "member's node cannot hold; animate the owner, or turn the member before the timeline")
    elif stretches:
        for n in chain:
            if not _not_turned(n):
                raise NotImplementedError(
                    f"{what} stretches {subject!r} unevenly, drawn inside {getattr(n, _owner_attr())!r}, which is "
                    "turned: along the scene's axes the stretch is a shear in its coordinates, which the member's "
                    "node cannot hold; animate the owner, or stretch the member before the timeline")
    for n in chain:
        if any(not is_expr(c) and c == 0 for c in (fold(x) for x in n.base("scale"))):
            raise NotImplementedError(f"{what} moves {subject!r} inside {getattr(n, _owner_attr())!r}, which is "
                                      "collapsed (a scale of 0): a move has no measure in its coordinates; move it "
                                      "once the container has its size, or move the container")
    if turns:
        unturned_by_itself()
    W = _world_linear(node.parent, captured)
    t = None

    def frame_t():
        nonlocal t
        if t is None:
            world = [node.read_world(12 + i, captured=captured) for i in range(3)]
            own = [node.read("translation", i, captured=captured) for i in range(3)]
            t = [add(world[i], -_dot([W[j][i] for j in range(3)], own)) for i in range(3)]
        return t

    return W, frame_t


def member_frame(node, captured: bool, what: str, subject, **checks):
    """The kernel's `lowering.member_frame` where the base has it, else `_member_frame`."""
    from palladion.mobject import lowering

    return getattr(lowering, "member_frame", _member_frame)(node, captured, what, subject, **checks)


def _framed(node, handle, what: str, turns: bool, scales: bool, tilts: bool) -> Frame:
    """The frame of `node` (`member_frame`, captured when the animation starts), where a
    direct form's map can be written there; refused as the kernel refuses a member's
    `.animate`, and beyond it where the compile cannot weigh the map yet (a turn out of
    the plane) or this package cannot prove it keeps a member on an in-world card."""
    from palladion.mobject.embed import _card_above, _draws_flat

    read = member_frame(node, True, what, handle, turns=turns, sizes=scales)
    if read is None:
        return ROOT
    if tilts:
        raise NotImplementedError(
            f"{what} turns {handle!r} out of the plane, drawn inside {node.parent.type_name}: through the owner's "
            "transform the turn is taken into the owner's coordinates as they stand when it starts, which holds only "
            "while nothing stretches the owner unevenly, even in depth alone, before or beside it, and the compile "
            "does not weigh that for a turn out of the plane yet: no form here turns a member out of the plane; "
            "turn the owner, or turn the member before the timeline")
    card = _card_above(node)
    if card is not None and _draws_flat(node):
        raise NotImplementedError(f"{what} moves {handle!r}, drawn on the in-world plane of "
                                  f"{card.type_name} {card.key or ''}".rstrip()
                                  + ", by a map read when it starts (a centre or a pivot), which cannot be proved to "
                                    "keep it on that plane: a plane draws what it holds flat, so that depth would not "
                                    "be drawn; animate the card, or move it with `.animate` by vectors and about "
                                    "points given as numbers")
    return Frame(read)


def placed(handle, what: str, members=None, *, turns: bool = False, scales: bool = False,
           tilts: bool = False) -> list[tuple]:
    """`(node, index, count, frame)` of each node a map of `handle`'s family moves: each
    node no other node of the family draws, at the scene's root (or still to be put
    there) or drawn inside an owner (its `Frame`, where the map can be written there:
    `turns` about OUT, `scales` uniformly, `tilts` out of the plane); one drawn inside
    another of the family moves with it. Under a lag, `members` are the drawn members in
    Manim's order (`family_members_with_points()`, asked at the hand-over), and each node
    is one of them, at its index."""
    from palladion.mobject.handle import family_nodes
    from palladion.mobject.membership import _is_root

    nodes = family_nodes([handle], what)
    ids = {id(n) for n in nodes}
    top = []
    for n in nodes:
        p = n.parent
        while p is not None and not _is_root(p) and id(p) not in ids:
            p = p.parent
        if p is None or _is_root(p):  # no other node of the family draws it
            top.append((n, _framed(n, handle, what, turns, scales, tilts)))
    if members is None:
        return [(n, 0, 1, f) for n, f in top]
    index = {id(m.node): i for i, m in enumerate(members) if m.node is not None}
    roots = {id(n) for n, _ in top}
    if len(members) > 1 and (len(index) != len(members) or roots != set(index)):
        raise NotImplementedError(f"{what}(lag_ratio=...) staggers the drawn members of {handle!r}, which a node of it "
                                  "carries as one: one transform cannot stagger what it carries; write it without a "
                                  "lag_ratio, or stagger animations of its own members")
    return [(n, index.get(id(n), 0), len(members), f) for n, f in top]


def scales_plainly(handle) -> bool:
    """Whether `handle`'s own `scale` is the plain map `x -> p + k (x - p)` of its family's
    points and nothing else: its `scale(k, about_point=p)`, recorded on a chain that is
    discarded, edits each carrier by exactly that map, once, and records nothing more (no
    paint or style, no value, no turn). A `scale` that also sets the stroke, or keeps tips
    at their size (and reads the points to do it, which the chain refuses), is not.

    The kernel's own question (`scales_plainly` of `mobject/animate.py`, in the line-ends
    patch V3 takes) is the same; once it is on the base this is a call to it."""
    k, about = 0.75, np.array([0.375, -0.25, 0.125])  # a factor and a point no default coincides with
    chain = handle.animate
    try:
        chain.scale(k, about_point=about)
    except NotImplementedError:  # the class's `scale` reads the points: it is more than the map
        return False
    vs = chain._views
    carriers = {id(c) for c in vs.view(handle)._carriers()}
    for v in vs.views.values():
        real, ops = v._real, v._ops
        style, real_style = v.__dict__.get("_style"), real.__dict__.get("_style")
        if v._paint or v._values or v._drawn_whole or v._turned or (style is not None and (
                style.keys() != real_style.keys() or any(style[key] is not real_style[key] for key in style))):
            return False
        if id(v) not in carriers:
            if ops:
                return False
            continue
        if len(ops) != 1 or ops[0][0] != "affine" or ops[0][3] is not None:
            return False
        L, at = np.asarray(ops[0][1]), np.asarray(ops[0][2])
        if L.dtype == object or at.dtype == object or not (np.array_equal(L, k * np.identity(3))
                                                           and np.array_equal(at, about)):
            return False
    return not vs.turning


def own_scale(handle, what: str, how: str, *, grows: bool = False) -> None:
    """Refuses, at the hand-over, an animation whose Manim counterpart edits `handle` with
    its own `scale` (`how`: where Manim calls it) when that `scale` is not the plain map of
    its points (`scales_plainly`): Manim's points are then not one transform of its nodes,
    and no form here carries them until the morphs. `grows`: the animation grows its
    subject from nothing, and `GrowArrow`, which builds, grows an arrow from its start."""
    if scales_plainly(handle):
        return
    also = (" To grow an arrow from its start instead, `GrowArrow` builds (it scales the tips with the line, as "
            "Manim's `scale_tips=True` does).") if grows else ""
    raise NotImplementedError(f"{what} of {handle!r}: Manim's {what} {how} with the subject's own `scale`, and "
                              f"{handle!r}'s `scale` does more than scale its points (it keeps a part at its size or "
                              f"sets its style), so Manim's points are not one transform of its nodes. No form here "
                              f"carries that yet: the morph to a copy edited by that `scale` will (V5's morph forms, "
                              f"M3).{also}")


def drawn(handle, lag_ratio) -> list | None:
    """The drawn members a lag staggers, in Manim's order, or None without a lag."""
    return handle.family_members_with_points() if lag_ratio else None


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


__all__ = ["Frame", "ROOT", "scales_plainly", "own_scale", "placed", "drawn", "captured_point", "turn_matrix", "about",
           "compose"]
