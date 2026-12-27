"""Lowering an `.animate` chain (`animate.py`) to clips (C3 AD7; owner V3): the composed map
of a view's recorded edits, `x -> A x + b`, as progress clips of a node's translation,
angle and scale. Without a turn these are Manim's straight lines (a translation and a
scale per axis); with one, a turn about the map's fixed point, scaled by a factor of
either sign, so the ends are Manim's. Paint and tracker values move from the current
value toward their targets.
"""

from __future__ import annotations

import math

import numpy as np

from palladion.core.nodes import FromCurrent
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.animation import Change

from .frame import add, affine_vector, hand, own_linear
from .values import fold, is_expr
from palladion.core import FROM_CURRENT
from .membership import in_hand, owner_of

_TOL = 1e-12


def _from_current():
    return FROM_CURRENT


def _toward(target: tuple, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(add(c, r * add(t, -c)) for c, t in zip(cur, target, strict=True))

    return value


def _toward_arc(target: tuple, r_of, arc: float):
    """A tracker's value `(x, y)` (Manim's `ValueTracker` keeps it as its one point's x and
    y) toward `target` along Manim's arc (`ValueTracker.interpolate` runs the Transform's
    `path_func` on its points; `path_along_arc`, utils/paths.py of 0.20.1): in complex numbers
    `cur + (target - cur) w (1 - e^(i a arc))`, `w = (1 + i cot(arc/2)) / 2` (1/2 at a half
    turn), at the rate's progress `a`. `arc` is signed about OUT."""
    from palladion import expr as X

    q = 0.0 if abs(arc) == math.pi else 1.0 / math.tan(arc / 2)

    def value(p, cur):
        t = r_of(p) * arc
        u, v = add(1.0, -X.cos(t)), -X.sin(t)  # 1 - e^(i t)
        gr, gi = 0.5 * add(u, -(q * v)), 0.5 * add(v, q * u)  # w (1 - e^(i t))
        dr, di = add(target[0], -cur[0]), add(target[1], -cur[1])
        return (add(cur[0], add(dr * gr, -(di * gi))), add(cur[1], add(dr * gi, di * gr)))

    return value


def _composed(v):
    """The composed map of the view's edits, `x -> A x + b`, with the total turn about
    OUT and the first turn's point (None when nothing turns), or a `spin.Turn` where the
    chain turns out of the plane; refused here, at the author's line, when a node's
    transform could not follow it."""
    from . import spin

    ops = _in_start_frame(v)
    if any(op[0] == "affine" and isinstance(op[3], spin.Turn) for op in ops):
        return spin.composed(v, ops)
    A = np.identity(3)
    b = [0.0, 0.0, 0.0]
    theta, centre = 0.0, None
    for op in ops:
        if op[0] == "shift":
            b = [add(b[i], op[1][i]) for i in range(3)]
            continue
        L, about, turn = op[1], op[2], op[3]
        if turn is not None:
            theta += turn
            if centre is None:
                centre = [fold(c) for c in about]
        A = _matmul(L, A)
        b = affine_vector(L, b, about)
    k = None
    if centre is not None and A.dtype == object:
        raise NotImplementedError(f"`.animate` on {v._real!r} sizes it by a length read at the start and turns it in "
                                  "one chain: write the turn as an animation of its own")
    if centre is not None:  # A's plane part must be k · R(theta), k of either sign
        A2 = A[:2, :2]
        Rt = np.array([[math.cos(theta), -math.sin(theta)], [math.sin(theta), math.cos(theta)]])
        k = math.sqrt(abs(np.linalg.det(A2)))
        if np.max(np.abs(A2 + k * Rt)) < 1e-9 * max(1.0, k):
            k = -k  # a negative scale: the plane turned by a half turn more, kept as the scale's sign
        if not k or np.max(np.abs(A2 - k * Rt)) > 1e-9 * max(1.0, abs(k)) \
                or np.any(np.abs(A[2, :2]) > _TOL) or np.any(np.abs(A[:2, 2]) > _TOL):
            raise NotImplementedError(f"`.animate` on {v._real!r} turns it and stretches it unevenly, which a node's "
                                      "transform cannot hold (a shear): write the stretch as an animation of its "
                                      "own before the turn")
    return A, b, theta, centre, k


def _in_start_frame(v) -> list:
    """The view's edits as maps of the scene as it stands at the chain's start. Manim
    applies an edit to points as the edits written before it left them, so a member's
    edit written after edits of the owners above it is `P^-1 m P`, `P` what those owners'
    edits did so far: their clips then carry the member through `P` as they move its
    frame. Refused where that is not a move, a turn or a stretch along the axes (an edit
    after an owner's turn or uneven stretch that the two do not commute through)."""
    prior = _owner_ops(v)
    return [_one_in_start_frame(v, op, prior) for op in v._ops] if prior else v._ops


def _owner_ops(v) -> list:
    """`(op, owner)` of the chain's edits of the owners above the view, in the order written."""
    prior, h = [], v._real
    while (o := owner_of(h)) is not None:
        ov = v._vs.views.get(id(o))
        if ov is not None:
            prior.extend((op, o) for op in ov._ops)
        h = o
    prior.sort(key=lambda x: x[0][-1])
    return prior


def _one_in_start_frame(v, op, prior) -> tuple:
    before = [x for x in prior if x[0][-1] < op[-1]]
    if not before:
        return op
    A, b = np.identity(3), [0.0, 0.0, 0.0]
    for o_op, _ in before:
        if o_op[0] == "shift":
            b = [add(b[i], o_op[1][i]) for i in range(3)]
        else:
            L, about = o_op[1], o_op[2]
            d = [add(b[j], -about[j]) for j in range(3)]
            A = _matmul(L, A)
            b = [add(_dot_mul([L[i, j] for j in range(3)], d), about[i]) for i in range(3)]
    return _conjugated(v, op, A, b, before[-1][1])


def _check_move(v) -> None:
    """At the author's line, the view's last edit (a move) in the start frame: refused
    there if it cannot be; nothing to do for a handle no owner holds."""
    prior = _owner_ops(v)
    if prior:
        _one_in_start_frame(v, v._ops[-1], prior)


def _conjugated(v, op, A, b, owner) -> tuple:
    """`op` as `P^-1 op P`, `P = x -> A x + b`, where that is exact: `A` numeric and
    invertible, or a size read at the start (diagonal, `_sized`) that the edit commutes
    with and that nothing is divided by (a read length may be 0)."""
    def refuse():
        verb = "turns" if op[0] == "affine" and op[3] is not None else "stretches"
        raise NotImplementedError(f"`.animate` {verb} {v._real!r} after its owner {owner!r} was turned or stretched "
                                  "unevenly in the same chain: in the owner's coordinates as the chain left them "
                                  "that is a shear, which the member's node cannot hold; write the member's edit "
                                  "before the owner's, or as an animation of its own")

    symbolic = A.dtype == object
    if symbolic:
        if any(_nonzero(A[i, j]) for i in range(3) for j in range(3) if i != j):
            refuse()
    else:
        if abs(np.linalg.det(A)) <= 1e-12 * float(np.max(np.abs(A))) ** 3:
            raise NotImplementedError(f"`.animate` edits {v._real!r} after its owner {owner!r} was collapsed (a "
                                      "scale of 0) in the same chain: the edit has no measure there; write the "
                                      "member's edit before the owner's, or as an animation of its own")
        Ai = np.linalg.inv(A)

    def back(x):  # A^-1 x
        if not any(_nonzero(c) for c in x):
            return [0.0, 0.0, 0.0]
        if symbolic:
            raise NotImplementedError(f"`.animate` edits {v._real!r} after its owner {owner!r} was sized by a length "
                                      "read at the start in the same chain: in the owner's coordinates the edit is "
                                      "divided by that length, which may be 0; write the member's edit before the "
                                      "owner's, or as an animation of its own")
        return [_dot([Ai[i, j] for j in range(3)], x) for i in range(3)]

    if op[0] == "shift":
        return ("shift", back(op[1]), op[-1])
    L, about, turn = op[1], op[2], op[3]
    if symbolic:  # diagonal: a stretch along the axes commutes with it, a turn where it is even in the plane
        if (turn is not None and (_differs(A[0, 0], A[1, 1]) or isinstance(turn, tuple) and _differs(A[0, 0], A[2, 2]))) \
                or (turn is None and any(_nonzero(L[i, j]) for i in range(3) for j in range(3) if i != j)):
            refuse()
        L2 = L
    else:
        L2 = _matmul(_matmul(Ai, L), A)
        from . import spin

        if turn is not None and (isinstance(turn, spin.Turn) or np.any(np.abs(A[2, :2]) > _TOL)):
            u = Ai @ np.array(turn.axis if isinstance(turn, spin.Turn) else (0.0, 0.0, 1.0))
            k = float(np.cbrt(np.linalg.det(A)))
            if k < 0 or np.abs(A @ A.T / k**2 - np.identity(3)).max() > 1e-9:
                refuse()
            return ("affine", L2, back([add(about[i], -b[i]) for i in range(3)]),
                    spin.Turn(tuple(float(c) for c in u / np.linalg.norm(u)),
                              turn.angle if isinstance(turn, spin.Turn) else turn), op[-1])
        if L2.dtype != object:
            scale = max(1.0, float(np.max(np.abs(L2))))
            L2 = np.where(np.abs(L2) < 1e-12 * scale, 0.0, L2)
        if turn is None:
            if any(_nonzero(L2[i, j]) for i in range(3) for j in range(3) if i != j):
                refuse()
        else:
            A2 = A[:2, :2]
            g = A2.T @ A2
            if abs(g[0, 1]) > 1e-9 * abs(g[0, 0]) or abs(g[0, 0] - g[1, 1]) > 1e-9 * abs(g[0, 0]) \
                    or np.any(np.abs(A[2, :2]) > _TOL) or np.any(np.abs(A[:2, 2]) > _TOL):
                refuse()
            if np.linalg.det(A2) < 0:  # through a mirror the turn runs the other way
                turn = -turn
    return ("affine", L2, back([add(about[i], -b[i]) for i in range(3)]), turn, op[-1])


def _placement_changes(v, node, r_of) -> list[Change]:
    """The node's translation, angle and scale under the composed map of the view's edits."""
    from .membership import _is_root

    if v._ops and v._ops[0][0] == "ends":  # put_start_and_end_on, set_angle (V5): alone in its chain
        if _arc_of(v) is not None:
            _refuse_arc(v, "a line's ends set (`put_start_and_end_on`, `set_angle`)")
        return _ends_changes(v, node, r_of)
    if v._ops and v._ops[0][0] == "pose":  # `set(placement=...)`: in the node's own coordinates, alone in its chain
        from .pose import changes

        if _arc_of(v) is not None:
            _refuse_arc(v, "`set(placement=...)`")
        return changes(v, node, r_of)
    if (spun := _spun(v, node, r_of)) is not None:
        return spun
    if node.parent is not None and not _is_root(node.parent) or in_hand(node) is not None:  # an owner's, attached or still to be introduced
        return _member_changes(v, node, r_of)
    return _node_changes(v, node, *_composed(v), r_of)


def _spun(v, node, r_of) -> list[Change] | None:
    """The chain's changes where its turn is written on the node's `rotation` (`spin.py`): a turn out of the plane, and
    a turn about OUT of what is 3D, or stands turned out of the plane already or inside a mirror. None for any other."""
    from . import spin

    A, b, theta, centre, k = _composed(v)
    if centre is None:
        return None
    if not isinstance(theta, spin.Turn):
        if abs(float(A[2, 2]) - k) > _TOL * max(1.0, abs(k)) or spin.on_card(node) or not (
                spin.solid(node) or spin.tilted(node) or any(spin.tilted(n) or hand(n) < 0 for n in _chain(node))):
            return None
        centre, M = [*centre[:2], 0.0], np.identity(2) - A[:2, :2]
        if abs(np.linalg.det(M)) > 1e-9:  # the map's fixed point, as for what is flat beside it (`_node_changes`)
            centre[:2] = spin._linear(np.linalg.inv(M), b[:2])
        theta = spin.Turn((0.0, 0.0, 1.0), theta)
    elif spin.on_card(node):
        raise NotImplementedError(f"`.animate` turns {v._real!r} out of the plane of the card it is drawn flat on, "
                                  "which draws what it holds flat: turn the card")
    if _arc_of(v) is not None:
        _refuse_arc(v, "a turn in space")
    e = [add(add(_dot(A[i], centre), b[i]), -centre[i]) for i in range(3)]
    e = [0.0 if not is_expr(fold(x)) and abs(x) < 1e-12 else x for x in e]
    read = member_frame(node, v._vs.captured, "`.animate`", v._real, spins=True, call=_baked_call(v))
    return spin.changes(node, read, theta.axis, centre, lambda p: r_of(p) * theta.angle,
                        (lambda p: add(1.0, r_of(p) * (k - 1))) if abs(k - 1) > _TOL else None,
                        (lambda p: [spin.mul(r_of(p), x) for x in e]) if any(map(_nonzero, e)) else None,
                        chain=v._vs.builder)


def _node_changes(v, node, A, b, theta, centre, k, r_of, local_point=None) -> list[Change]:
    """`x -> A x + b` as the node's translation, angle and scale, in the coordinates the
    node is drawn in; `local_point` takes a scene point there (None at the scene's root,
    where nothing above the node turns or stretches what it draws)."""
    chain = v._vs.builder
    arc = _arc_of(v)
    if arc is not None and (arcs := _arc_changes(v, node, A, b, arc, r_of, chain)) is not None:
        return arcs
    out = []
    if centre is None:  # no turn: Manim's straight lines (a stretch of an unturned node)
        d = np.diag(A).copy()
        out.append(Change(node, "translation", _translation_lines(d, b, r_of), chain=chain))
        if any(_not_one(x) for x in d):
            stretch = _differs(d[0], d[1])
            if stretch:
                _unturned(node, v)
            elif _differs(d[0], d[2]):  # in depth only: a turn about OUT keeps it, a tilt does not
                _untilted(node, v)
            out.append(Change(node, "scale", _scale_lines(d, r_of), stretches=stretch, chain=chain,
                              deepens=not stretch and _differs(d[0], d[2])))
        return out
    _unturned_by_itself(node, "`.animate`", v._real)
    A2 = A[:2, :2]
    kz = float(A[2, 2])
    M = np.identity(2) - A2
    if abs(np.linalg.det(M)) > 1e-9:  # the map's fixed point: the turn is about it
        Minv = np.linalg.inv(M)
        c = [add(Minv[i, 0] * b[0] if Minv[i, 0] else 0.0, Minv[i, 1] * b[1] if Minv[i, 1] else 0.0)
             for i in range(2)]
        e = [0.0, 0.0]
    else:  # whole turns: about the first turn's point, and what is left a move along a line
        c = (centre if local_point is None else local_point(centre))[:2]
        e = [add(add(add(A2[i, 0] * c[0], A2[i, 1] * c[1]), b[i]), -c[i]) for i in range(2)]
    out.append(Change(node, "translation", _translation_turn(theta, k, kz, c, e, b[2], r_of), chain=chain))
    out.append(Change(node, "angle", lambda p, cur: (add(cur[0], r_of(p) * theta),), from_scene=True, chain=chain))
    if abs(k - 1) > _TOL or abs(kz - 1) > _TOL:
        out.append(Change(node, "scale", _scale_lines(np.array([k, k, kz]), r_of), chain=chain,
                          deepens=abs(kz - k) > _TOL * max(1.0, abs(k))))
    return out


def _member_changes(v, node, r_of) -> list[Change]:
    """A member drawn inside owners' nodes, in the frame `y -> W y + t` it is drawn in
    (`member_frame`, read at the clip's start). There the scene map is
    `y -> W^-1 A W y + W^-1((A - I) t + b)`, the same map with `b` taken in when `A`
    commutes with `W`: always for a uniform scale, for a turn when the chain is turned
    only about OUT and scaled evenly in its plane, for an uneven stretch when the chain
    is not turned. Bases are checked by `member_frame`; a clip that breaks it is the
    compile's to refuse. An owner that moves during the clip carries the member's change
    with it."""
    A, b, theta, centre, k = _composed(v)
    stretches = centre is None and (_differs(A[0, 0], A[1, 1]) or _differs(A[0, 0], A[2, 2]))
    W, frame_t = member_frame(node, v._vs.captured, "`.animate`", v._real,
                              turns=centre is not None or _arc_of(v) is not None,
                              stretches=stretches, depth=(A, b), call=_baked_call(v))
    v_ = list(b)
    if any(_not_one(A[i, i]) or (i != j and _nonzero(A[i, j])) for i in range(3) for j in range(3)):
        tf = frame_t()
        for i in range(3):
            for j in range(3):
                a = add(A[i, j], -1.0) if i == j else A[i, j]
                if _nonzero(a):
                    v_[i] = add(v_[i], a * tf[j])
    local = _solve(W, v_)
    return _node_changes(v, node, A, local, theta, centre, k, r_of,
                         local_point=lambda p: _solve(W, [add(p[i], -frame_t()[i]) for i in range(3)]))


def member_frame(node, captured: bool, what: str, subject, *, turns: bool = False, stretches: bool = False,
                 depth=None, call=None, spins: bool = False):
    """The coordinates `node` is drawn in, where a map of the scene is written on the
    node's own transform (`.animate`'s lowering, and any animation that writes such a map
    on a member): None at the scene's root; else `(W, t)`, `W` the linear part of its
    parent's world transform (its columns) and `t()` its world translation less `W` times
    its own, what the engine places before the node's own transform (a glyph's origin, an
    item's slot) included, read once; both read at the clip's start where `captured`.

    Validated for the map: `turns` about the scene's OUT, `stretches` (unevenly
    along the scene's axes), `spins` (about any axis, on its `rotation`), and `depth=(A, b)` the map `x -> A x + b`, for a node drawn
    flat on an in-world card. Refused, naming `what` (the animation) and
    `subject`: a node inside another that no owner stands for; a turn under an owner
    stretched unevenly or turned out of the plane, a stretch under a turned one (a shear in its coordinates); an owner collapsed by its base; a
    depth off the card's plane; a turn of a node whose own `rotation` is turned (its
    `angle` is then not about the scene's OUT). The bases are read; what a clip does
    before or beside the map is the compile's to refuse, and what a hand that has it does (`check_in_hand`). In a bake's `call`, the card's plane
    is the frame's (the call's served transform, as `W` is), and its refusal the bake's."""
    from .membership import _is_root

    held = in_hand(node)
    if held is None and (node.parent is None or _is_root(node.parent)):
        if turns:
            _unturned_by_itself(node, what, subject)
        return None
    chain = _chain(node)
    if any(getattr(n, _owner_attr(), None) is None for n in chain):
        raise NotImplementedError(f"{what} moves {subject!r}, whose node is drawn inside another's "
                                  f"({node.parent.type_name}), which no owner stands for: a move in the scene's "
                                  "coordinates through its transform is not available yet; animate the owner, or move "
                                  "the part before the timeline")
    if spins:
        from .spin import even

        for n in chain:
            if not even(n):
                raise NotImplementedError(
                    f"{what} turns {subject!r}, drawn inside {getattr(n, _owner_attr())!r}, which is stretched "
                    "unevenly: through its transform the turn is a shear, which the member's node cannot hold; "
                    "animate the owner, or turn the member before the timeline")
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
    _uncollapsed(what, subject, chain)
    if depth is not None:
        _on_plane(what, subject, node, *depth, call=call, captured=captured)
    if turns:
        _unturned_by_itself(node, what, subject)
    W = _world_linear(node.parent if held is None else held, captured)
    t = None

    def frame_t():
        nonlocal t
        if t is None:
            world = [node.read_world(12 + i, captured=captured) for i in range(3)]
            own = [node.read("translation", i, captured=captured) for i in range(3)]
            t = [add(world[i], -_dot([W[j][i] for j in range(3)], own)) for i in range(3)]
        return t

    return W, frame_t


def _on_plane(what, subject, node, A, b, *, call=None, captured: bool = True) -> None:
    """A member drawn flat on an in-world card (`embed`) is drawn by the x and y of its
    node alone: refused where the map moves it off the card's plane, a depth the plane
    would not draw, as a base edit's depth is (`embed.refuse_off_plane`). The plane is the
    one the bases place (what a clip reaches is its own to say), or in a bake's `call` the
    one the frame places (`_served_frame`); a depth that depends on a value read at the start
    cannot be proved 0, and is refused too."""
    from .embed import _card_above, _draws_flat

    card = _card_above(node)
    if card is None or not _draws_flat(node):
        return
    where = f"{card.type_name} {card.key or ''}".rstrip()

    def refuse(why):
        if call is not None:
            from palladion.animation.updaters import UpdaterRefused

            raise UpdaterRefused(f"{call.who()} moves {subject!r}, drawn on the in-world plane of {where}, {why}: a "
                                 "plane draws what it holds flat (each node by its x and y), so that depth would not "
                                 "be drawn.")
        raise NotImplementedError(f"{what} moves {subject!r}, drawn on the in-world plane of {where}, {why}: a "
                                  "plane draws what it holds flat (each node by its x and y), so that depth would not "
                                  "be drawn; move, scale and turn it along the plane by vectors and about points "
                                  "given as numbers, or animate the card")

    W, t = _served_frame(node.parent, captured) if call is not None else _base_frame(node.parent)
    if W is None:
        refuse("by a map whose depth there cannot be proved to keep it on that plane (the plane is turned or "
               "scaled by values that are not numbers)")
    n = np.linalg.inv(W)[2]  # the depth, in the node's frame, of a scene vector: the linear part's alone
    depth = 0.0
    for i in range(3):
        if abs(n[i]) <= 1e-12:
            continue
        vi = b[i]
        for j in range(3):  # the frame's origin enters only through what the map scales or turns (a pivot)
            a = add(A[i, j], -1.0) if i == j else A[i, j]
            if _nonzero(a):
                if t is None:
                    refuse("about a point whose depth there cannot be proved 0 (the plane is placed by values "
                           "that are not numbers)")
                vi = add(vi, _mul(a, float(t[j])))
        vi = fold(vi)
        if is_expr(vi):
            refuse("by an amount read at the start, which cannot be proved to keep it on that plane")
        depth += n[i] * vi
    if abs(depth) > 1e-9:
        refuse(f"off that plane (a depth of {depth:g} in its coordinates)")


def _served_frame(node, captured: bool):
    """`(W, t)` as `_base_frame` gives them, read through the call's served transform (the
    frame's, an earlier call's edits included), each None where it is not a number."""
    cols = [[fold(x) for x in col] for col in _world_linear(node, captured)]
    W = np.array(cols, dtype=float).T if all(isinstance(x, (int, float)) for c in cols for x in c) else None
    t = [fold(node.read_world(12 + i, captured=captured)) for i in range(3)]
    return W, (np.array(t, dtype=float) if all(isinstance(x, (int, float)) for x in t) else None)


def _base_frame(node):
    """`(W, t)`, `node`'s world transform as its authored bases place it (beneath any
    clips), each None where a base it needs is not a number: `W` the linear part, `t`
    the translation."""
    from .frame import authored, quaternion_matrix

    path = []
    while node is not None:
        path.append(node)
        node = node.parent
    W, t = np.identity(3), np.zeros(3)
    for n in reversed(path):
        lin = [authored(n, name) for name in ("rotation", "angle", "scale")]
        if any(isinstance(x, FromCurrent) for x in lin):
            return None, None
        q, ang, sc = ([fold(c) for c in lin[0]], fold(lin[1] if not isinstance(lin[1], (tuple, list)) else lin[1][0]),
                      [fold(c) for c in lin[2]])
        if not all(isinstance(c, (int, float)) for c in (*q, ang, *sc)):
            return None, None
        tr = authored(n, "translation")
        if t is not None:
            tv = None if isinstance(tr, FromCurrent) else [fold(c) for c in tr]
            t = (t + W @ np.array(tv, dtype=float)) if tv is not None and all(
                isinstance(c, (int, float)) for c in tv) else None
        c, s_ = math.cos(ang), math.sin(ang)
        L = quaternion_matrix(q) @ np.array([[c, -s_, 0.0], [s_, c, 0.0], [0.0, 0.0, 1.0]]) @ np.diag(sc)
        W = W @ L
    return W, t




def _plane_turn_only(n) -> bool:
    """Whether a node's base is turned only about OUT and scaled evenly in its plane."""
    s = own_linear(n, "scale")
    q = own_linear(n, "rotation")
    if not all(isinstance(c, float) and abs(c) <= _TOL for c in (q[0], q[1])):
        return False
    if s[0] is s[1]:  # one value, whatever it is
        return True
    return (all(isinstance(c, float) for c in (s[0], s[1]))
            and abs(s[0] - s[1]) <= _TOL * max(abs(s[0]), abs(s[1])))


def hand_of(change):
    """The group in which a hand has at some time what a change that asks for the scene's axes is of, or None."""
    if not (change.stretches or change.from_scene):
        return None
    return next((x for n in (change.node, *_chain(change.node)) if (x := in_hand(n)) is not None), None)


def check_in_hand(change, lies) -> None:
    """Refuses a change along the scene's axes of what lies in a hand, or where one put it, turned so that its node can't hold it: `lies`, sixteen numbers, is how the
    hand has it as the change starts (`rig.holding`). A stretch of what is turned at all is a shear there, and a turn about OUT of what is turned out of the plane is
    none of its `angle`."""
    M = np.reshape(lies, (4, 4))[:3, :3]
    if change.stretches and abs(M - np.diag(np.diag(M))).max() > 1e-3:  # less is no shear that shows
        does, why = "stretches", "along the scene's axes that is a shear, which its node cannot hold. Stretch it before a hand takes it, or while it is held as it lay"
    elif change.from_scene and abs(M[2, 2] - 1.0) > 1e-6:
        does, why = "turns", "its `angle` turns it about its own axis, not the scene's. Turn it by the hand (`\"turn\"`, `\"nod\"`, `\"tilt\"` of its pose), or before one takes it"
    else:
        return
    raise NotImplementedError(f"`.animate` {does} {change.node.type_name} {change.node.key or ''}".rstrip() + ("" if does == "turns" else " unevenly") + f", which a hand has turned by then: {why}")


def _not_turned(n) -> bool:
    a, = own_linear(n, "angle")
    q = own_linear(n, "rotation")
    return all(isinstance(c, float) and abs(c) <= _TOL for c in (a, *q[:3]))


def _ends_changes(v, node, r_of) -> list[Change]:
    """`put_start_and_end_on` (V5): the ends `A0`, `B0` captured at the start travel on
    straight lines to `A1`, `B1`, and the node follows by the similarity `x -> q x + c` of
    the plane (complex `q`) that carries `A0`, `B0` to them at each instant: its
    translation mapped, its angle turned by `arg q`, its scale times `|q|` in the plane;
    depth moves with the start. Ends that coincide at the start (collapsed by an earlier
    scale of 0) give the identity, not a division by zero."""
    from palladion import expr as X

    frame = member_frame(node, v._vs.captured, "`.animate`", v._real, turns=True, call=_baked_call(v))
    ends = v._ops[0][1:5]
    if frame is not None:  # inside owners: the similarity of the ends as they stand in its coordinates
        from .embed import _card_above

        if _owner_ops(v):
            raise NotImplementedError(f"`.animate.put_start_and_end_on` (or `set_angle`) of {v._real!r} in one chain "
                                      "with an edit of its owner: write the two as animations of their own")
        if (card := _card_above(node)) is not None:
            raise NotImplementedError(f"`.animate.put_start_and_end_on` (or `set_angle`) of {v._real!r}, drawn on the "
                                      f"in-world plane of {card.type_name} {card.key or ''}".rstrip() + ": the ends "
                                      "are not checked to stay on that plane; animate the card, or set the ends "
                                      "before the timeline")
        W, frame_t = frame
        ends = [_solve(W, [add(p[i], -frame_t()[i]) for i in range(3)]) for p in ends]
    a0, b0, a1, b1 = ends
    chain = v._vs.builder
    dx, dy = add(b0[0], -a0[0]), add(b0[1], -a0[1])
    n = add(dx * dx, dy * dy)
    none = X.eq(n, 0.0)
    safe = X.where(none, 1.0, n)

    def similarity(p):
        r = r_of(p)
        a = [add(a0[i], r * add(a1[i], -a0[i])) for i in range(3)]
        b = [add(b0[i], r * add(b1[i], -b0[i])) for i in range(3)]
        wx, wy = add(b[0], -a[0]), add(b[1], -a[1])
        qr = X.where(none, 1.0, add(wx * dx, wy * dy) / safe)
        qi = X.where(none, 0.0, add(wy * dx, -(wx * dy)) / safe)
        cx = add(a[0], -add(qr * a0[0], -(qi * a0[1])))
        cy = add(a[1], -add(qi * a0[0], qr * a0[1]))
        return qr, qi, cx, cy, add(a[2], -a0[2])

    def translation(p, cur):
        qr, qi, cx, cy, dz = similarity(p)
        return (add(add(qr * cur[0], -(qi * cur[1])), cx), add(add(qi * cur[0], qr * cur[1]), cy), add(cur[2], dz))

    def angle(p, cur):
        qr, qi, *_ = similarity(p)
        return (add(cur[0], X.arctan2(qi, qr)),)

    def scale(p, cur):
        qr, qi, *_ = similarity(p)
        k = X.sqrt(add(qr * qr, qi * qi))
        return (cur[0] * k, cur[1] * k, cur[2])

    return [Change(node, "translation", translation, chain=chain, places=True),
            Change(node, "angle", angle, from_scene=True, chain=chain, places=True),
            Change(node, "scale", scale, chain=chain, places=True)]


def _chain(node) -> list:
    """The nodes above `node` below the scene's root (all of them when the top is not on
    the scene yet)."""
    from .membership import _is_root

    out, n = [], node.parent
    while n is not None and not _is_root(n):
        out.append(n)
        n = n.parent
    return out


def _owner_attr() -> str:
    from .membership import _OWNER

    return _OWNER


def _uncollapsed(what, subject, chain) -> None:
    for n in chain:
        if any(not is_expr(c) and c == 0 for c in (fold(x) for x in n.current("scale"))):
            raise NotImplementedError(f"{what} moves {subject!r} inside {getattr(n, _owner_attr())!r}, which is "
                                      "collapsed (a scale of 0): a move has no measure in its coordinates; move it "
                                      "once the container has its size, or move the container")


def _world_linear(node, captured: bool) -> list:
    """The linear part of `node`'s world transform, read: its columns."""
    return [[node.read_world(4 * col + row, captured=captured) for row in range(3)] for col in range(3)]


def _dot_mul(p, q):
    """`p · q`, adding no node for a term by 0."""
    out = 0.0
    for x, y in zip(p, q, strict=True):
        out = add(out, _mul(x, y))
    return out


def _dot(p, q):
    out = 0.0
    for x, y in zip(p, q, strict=True):
        if _nonzero(x) and _nonzero(y):
            out = add(out, x * y)
    return out


def _solve(W, b) -> list:
    """W^-1 b, W given by its columns, by the rows of the adjugate (W's column cross
    products) over the determinant. A W a clip has collapsed when it is read has no
    inverse: an edit under a collapse the compile can prove is refused, naming the clip
    (`AnimationBuilder._collapsed_owners`); one it cannot (a scale read from an
    expression, a clip it does not order) gives none here, not a non-finite one."""
    if not any(_nonzero(x) for x in b):
        return [0.0, 0.0, 0.0]

    def cross(p, q):
        return [add(p[1] * q[2], -(p[2] * q[1])), add(p[2] * q[0], -(p[0] * q[2])), add(p[0] * q[1], -(p[1] * q[0]))]

    rows = [cross(W[1], W[2]), cross(W[2], W[0]), cross(W[0], W[1])]
    det = _dot(W[0], rows[0])
    from palladion import expr as X

    singular = X.eq(det, 0.0)
    safe = X.where(singular, 1.0, det)
    return [X.where(singular, 0.0, _dot(r, b) / safe) for r in rows]


def _baked_call(v):
    """The bake's call whose record `v` is (`callform._Record`), or None for `.animate`'s view."""
    from palladion.animation.callform import Call

    vs = getattr(v, "_vs", None)
    return vs if isinstance(vs, Call) else None


def _shear_in_call(v) -> None:
    """In a bake's call, the bake's own refusal of an uneven stretch of a turned node: no clip
    or `.animate` is involved (a call turns a node in the plane only; a tilt it refuses)."""
    call = _baked_call(v)
    if call is not None:
        from palladion.animation.updaters import UpdaterRefused

        raise UpdaterRefused(f"{call.who()} stretches {v._real!r} unevenly while it is turned: in the scene's "
                             "coordinates that is a shear, which the object's transform cannot hold.")


def _unturned(node, v) -> None:
    """A stretch along the axes is a node's scale only where the node is not turned: its
    base must not be (a turn by a clip is the compile's to refuse)."""
    a, = own_linear(node, "angle")
    q = own_linear(node, "rotation")
    turned = not isinstance(a, float) or abs(a) > _TOL
    if turned or any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
        _shear_in_call(v)
        raise NotImplementedError(f"`.animate` stretches {v._real!r}, whose node is turned: in the scene's "
                                  "coordinates that is a shear, which a node's transform cannot hold: stretch it "
                                  "before it is turned, or write the shear as a warp (ApplyMatrix)")


def _unturned_by_itself(node, what, subject) -> None:
    """A turn about the scene's OUT is a turn of the node's `angle` only where its own
    `rotation` (its base; a clip's is the compile's to refuse) is not turned."""
    q = own_linear(node, "rotation")
    if any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
        raise NotImplementedError(f"{what} turns {subject!r} about the scene's OUT, whose node is turned by its own "
                                  "`rotation`: its `angle` turns it about its own axis, not the scene's, and a turn "
                                  "about the scene's axis is not available for it yet")


def _untilted(node, v) -> None:
    """A stretch in depth alone is a node's scale where the node's base moves no axis out
    of the plane: its turn, by `angle` or its quaternion, is about OUT."""
    q = own_linear(node, "rotation")
    if any(not isinstance(c, float) or abs(c) > _TOL for c in q[:2]):
        raise NotImplementedError(f"`.animate` stretches {v._real!r} in depth, whose node is turned out of the "
                                  "plane: in the scene's coordinates that is a shear, which a node's transform "
                                  "cannot hold: stretch it before it is turned, or write the shear as a warp "
                                  "(ApplyMatrix)")


def _arc_of(v):
    """The chain's arc (`.animate(path_arc=...)`), signed about OUT, or None for straight lines."""
    chain = getattr(v._vs, "builder", None)
    return getattr(chain, "_path_arc", None)


class ArcRefused(DiagnosticError, NotImplementedError):
    """`.animate(path_arc=...)` of a change the arc is not drawn for here (MANIM_FORM_UNSUPPORTED)."""


def _refuse_arc(v, why: str) -> None:
    from palladion.expr import call_site

    site = getattr(v._vs.builder, "site", None)  # the chain's own line
    file, line = site if site is not None and site[1] > 0 else call_site()
    raise ArcRefused(
        "MANIM_FORM_UNSUPPORTED",
        f"`.animate(path_arc=...)` of {v._vs.builder.mobjects[0]!r}: {why}, which is not drawn along Manim's arcs "
        "here. Morph it to a copy that holds the change instead: `target = mob.copy()`, the same calls on `target`, "
        "then `ReplacementTransform(mob, target, path_arc=angle)` (later reads read `target`)", file, line)


def _arc_changes(v, node, A, b, arc: float, r_of, chain) -> list[Change] | None:
    """`x -> A x + b` along Manim's arcs (`path_along_arc`, utils/paths.py of 0.20.1): each point
    `p` goes to its image `q` along the arc of angle `arc` about OUT through both, its centre
    `p + (q - p) w`, `w = (1 + i cot(arc/2)) / 2` (1/2 at a half turn), so at progress `a` it is
    at `p + (q - p) w (1 - e^(i a arc))`. Where the map's plane part is a similarity `k e^(i phi)`
    (a move, a turn, an even scale), in complex numbers that is `m p + n`, with
    `m = 1 + (a - 1) w (1 - e^(i a arc))` and `n = b w (1 - e^(i a arc))`: a similarity at every
    instant, the node's translation mapped by it, its angle turned by `arg m` and its scale times
    `|m|` in the plane. The arc turns about OUT, so depth stays where it is, as in Manim (whose
    arc keeps each point's z throughout, the end included). Any other map is refused by name."""
    from palladion import expr as X

    if A.dtype == object:
        _refuse_arc(v, "a size read at the start (a length the arc would scale by)")
    A2 = A[:2, :2]
    ar, ai = float(A2[0, 0]), float(A2[1, 0])
    tol = 1e-9 * max(1.0, abs(ar), abs(ai))
    if abs(A2[1, 1] - ar) > tol or abs(A2[0, 1] + ai) > tol:
        _refuse_arc(v, "a stretch or a mirror (a map that is not a turn and an even scale)")
    q = 0.0 if abs(arc) == math.pi else 1.0 / math.tan(arc / 2)  # Manim adds no offset at a half turn
    gr, gi = 0.5 * ((ar - 1.0) - ai * q), 0.5 * ((ar - 1.0) * q + ai)  # (a - 1) w
    hr = add(0.5 * b[0] if _nonzero(b[0]) else 0.0, -0.5 * q * b[1] if _nonzero(b[1]) and q else 0.0)  # b w
    hi = add(0.5 * b[1] if _nonzero(b[1]) else 0.0, 0.5 * q * b[0] if _nonzero(b[0]) and q else 0.0)
    moves = abs(ar - 1.0) > _TOL or abs(ai) > _TOL
    if not moves and not (_nonzero(b[0]) or _nonzero(b[1])):
        return None  # nothing moves in the plane: the straight path's changes (depth, if any)

    def chord(p):
        """`1 - e^(i a arc)` at the progress `p` (its two parts)."""
        t = r_of(p) * arc
        return add(1.0, -X.cos(t)), -X.sin(t)

    def similarity(p):
        u, w = chord(p)
        mr = add(1.0, add(gr * u, -(gi * w))) if moves else 1.0
        mi = add(gi * u, gr * w) if moves else 0.0
        nr, ni = add(hr * u, -(hi * w)), add(hi * u, hr * w)
        return mr, mi, nr, ni

    def translation(p, cur):
        mr, mi, nr, ni = similarity(p)
        if not moves:
            return add(cur[0], nr), add(cur[1], ni), cur[2]
        return (add(add(mr * cur[0], -(mi * cur[1])), nr), add(add(mi * cur[0], mr * cur[1]), ni), cur[2])

    out = [Change(node, "translation", translation, chain=chain)]
    if moves:  # the node turns and scales as m does
        _unturned_by_itself(node, "`.animate(path_arc=...)`", v._real)

        def angle(p, cur):
            mr, mi, _, _ = similarity(p)
            return (add(cur[0], X.arctan2(mi, mr)),)

        def scale(p, cur):
            mr, mi, _, _ = similarity(p)
            k = X.sqrt(add(mr * mr, mi * mi))
            return (cur[0] * k, cur[1] * k, cur[2])

        out.append(Change(node, "angle", angle, from_scene=True, chain=chain))
        out.append(Change(node, "scale", scale, chain=chain, deepens=True))
    return out


def _translation_lines(d, b, r_of):
    def value(p, cur):
        r = r_of(p)
        out = []
        for i in range(3):
            delta = add(add(d[i], -1.0) * cur[i] if _not_one(d[i]) else 0.0, b[i])
            out.append(add(cur[i], r * delta) if _nonzero(delta) else cur[i])
        return tuple(out)

    return value


def _scale_lines(d, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(cur[i] * add(1.0, r * add(d[i], -1.0)) if _not_one(d[i]) else cur[i] for i in range(3))

    return value


def _translation_turn(theta, k, kz, c, e, bz, r_of):
    """About `c` by `r · theta`, scaled by `1 + r (k - 1)`, plus `r · e`; z along a line."""
    from palladion import expr as X

    def value(p, cur):
        r = r_of(p)
        a = r * theta
        cs, sn = X.cos(a), X.sin(a)
        s = add(1.0, r * (k - 1))
        dx, dy = add(cur[0], -c[0]), add(cur[1], -c[1])
        x = add(add(c[0], s * add(cs * dx, -(sn * dy))), r * e[0] if _nonzero(e[0]) else 0.0)
        y = add(add(c[1], s * add(sn * dx, cs * dy)), r * e[1] if _nonzero(e[1]) else 0.0)
        z = add(cur[2], r * add((kz - 1) * cur[2] if kz != 1 else 0.0, bz)) if (kz != 1 or _nonzero(bz)) else cur[2]
        return (x, y, z)

    return value


def _matmul(L, A) -> np.ndarray:
    """`L @ A`, where either may hold expressions (a size read at the start): a product by
    0 or 1 adds no node, so a uniform scale keeps one expression on the diagonal."""
    if L.dtype != object and A.dtype != object:
        return L @ A

    mul = _mul
    out = np.empty((3, 3), dtype=object)
    for i in range(3):
        for j in range(3):
            acc = 0.0
            for k in range(3):
                acc = add(acc, mul(L[i, k], A[k, j]))
            out[i, j] = acc
    return out


def _mul(x, y):
    """`x * y`, adding no node for a product by 0 or 1."""
    x, y = fold(x), fold(y)
    if not is_expr(x) and x == 0 or not is_expr(y) and y == 0:
        return 0.0
    if not is_expr(x) and x == 1:
        return y
    if not is_expr(y) and y == 1:
        return x
    return x * y


def _not_one(v) -> bool:
    """Whether a factor may differ from 1 (an expression may)."""
    v = fold(v)
    return is_expr(v) or abs(v - 1) > _TOL


def _differs(a, b) -> bool:
    """Whether two factors may differ (one expression object is equal to itself)."""
    a, b = fold(a), fold(b)
    if is_expr(a) or is_expr(b):
        return a is not b
    return abs(a - b) > _TOL


def _nonzero(v) -> bool:
    v = fold(v)
    return not isinstance(v, (int, float)) or v != 0
