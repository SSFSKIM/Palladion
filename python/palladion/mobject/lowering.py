"""Lowering an `.animate` chain (`animate.py`) to clips (C3 AD7; owner V3): the composed map
of a view's recorded edits, `x -> A x + b`, as progress clips of where a node stands
(`form.Form`). Without a turn every point goes Manim's straight line; with one, the node
turns about the map's fixed point, scaled by a factor of either sign, so the ends are
Manim's. A chain that turns and stretches does each of its edits by the same share: the
turns stay turns, what lies between them goes straight, and the point it is first about
goes straight to its image (`_steps_at`). Paint and tracker values move from the current
value toward their targets.
"""

from __future__ import annotations

import math
from dataclasses import replace
from typing import NamedTuple

import numpy as np

from palladion.core.nodes import FromCurrent
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import _computed
from palladion.timeline.animation import Change

from .cuts import held_square
from .form import DEEP, LEANED, TILTED, TURNED, UNEVEN, Form, about_out, around, stands, straight
from .frame import add, affine_vector, hand, is_live, matmul3, mul, own_linear
from .values import fold, is_expr
from palladion.core import FROM_CURRENT
from .membership import HELD, in_hand, owner_of

_TOL = 1e-12


def _from_current():
    return FROM_CURRENT


def _toward(target: tuple, r_of, through=None):
    """From where it is to `target`; `through` two maps, there and back, by whose values it goes in even steps."""
    def value(p, cur):
        r = r_of(p)
        ends = (cur, target) if through is None else map(through[0], (_computed(cur), _computed(target)))
        out = tuple(add(c, r * add(t, -c)) for c, t in zip(*ends, strict=True))
        return out if through is None else tuple(through[1](_computed(out)))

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


class Composed(NamedTuple):
    """A chain's edits of one node as one map, `x -> A x + b`. `theta`: the total turn about OUT, or a `spin.Turn`, by which
    it goes there about `centre`, sized by `k`; None where nothing turns. `steps`: its edits in turn, where it goes by each. `still`: it
    is one turn, and its `centre` stays where it is."""

    A: np.ndarray
    b: list
    theta: object = 0.0
    centre: list | None = None
    k: float | None = None
    steps: tuple | None = None
    still: bool = False

    @property
    def plane(self) -> bool:
        """Whether it leaves what lies in the picture's plane there, all the way."""
        from . import spin

        maps = (self.A,) if self.steps is None else [m for m, _ in self.steps if m is not None]
        turns = (self.theta,) if self.steps is None else [t for _, t in self.steps]
        return not any(_nonzero(m[i, j]) for m in maps for i, j in ((0, 2), (1, 2), (2, 0), (2, 1))) and not any(
            isinstance(t.turn if isinstance(t, _Within) else t, spin.Turn) for t in turns)


class _Within(NamedTuple):
    """A turn as it lies in the coordinates that `A` takes to those it was given in: `A^-1 turn A`."""

    turn: object
    A: np.ndarray


def _composed(v) -> Composed:
    """The composed map of the view's edits."""
    from . import spin

    ops = _in_start_frame(v)
    turns = [op[3] for op in ops if op[0] == "affine" and op[3] is not None]
    A = np.identity(3)
    b = [0.0, 0.0, 0.0]
    theta, centre, first = 0.0, None, None
    for op in ops:
        if op[0] == "shift":
            b = [add(b[i], op[1][i]) for i in range(3)]
            continue
        L, about, turn = op[1], op[2], op[3]
        if first is None:  # where the point the first edit is about was before the moves written before it
            first = [add(about[i], mul(-1.0, b[i])) for i in range(3)]
        if turn is not None and centre is None:
            centre = [fold(c) for c in about]
        if isinstance(turn, float | int):
            theta += turn
        A = _matmul(L, A)
        b = affine_vector(L, b, about)
    if not turns:
        return Composed(A, b)
    if any(map(_found_at_start, turns)) and (found := _turned_by_what_is_left(ops, turns, A, b)) is not None:
        return found
    whole = not any(isinstance(t, _Within) for t in turns) and A.dtype != object
    if whole and any(isinstance(t, spin.Turn) for t in turns):
        if (spun := spin.composed(ops)) is not None:
            return Composed(*spun)
    elif whole:  # A's plane part is k · R(theta), k of either sign
        A2 = A[:2, :2]
        Rt = np.array([[math.cos(theta), -math.sin(theta)], [math.sin(theta), math.cos(theta)]])
        k = math.sqrt(abs(np.linalg.det(A2)))
        if np.max(np.abs(A2 + k * Rt)) < 1e-9 * max(1.0, k):
            k = -k  # a negative scale: the plane turned by a half turn more, kept as the scale's sign
        if k and np.max(np.abs(A2 - k * Rt)) <= 1e-9 * max(1.0, abs(k)) \
                and not np.any(np.abs(A[2, :2]) > _TOL) and not np.any(np.abs(A[:2, 2]) > _TOL):
            return Composed(A, b, theta, centre, k)
    steps = []
    for op in ops:
        if op[0] != "affine":
            continue
        if op[3] is not None:
            steps.append((None, op[3]))
        elif steps and steps[-1][0] is not None:
            steps[-1] = _matmul(op[1], steps[-1][0]), None
        else:
            steps.append((op[1], None))
    return Composed(A, b, None, first, None, tuple(steps))


def _found_at_start(turn) -> bool:
    """Whether how far it turns is found as the animation starts (`turn_to`)."""
    from . import spin

    return any(map(is_expr, (*turn.axis, turn.angle))) if isinstance(turn, spin.Turn) else is_expr(turn)


def _turned_by_what_is_left(ops, turns, A, b) -> Composed | None:
    """A chain with such a turn, and moves and even sizes beside it, as one map. None for any other."""
    from . import spin

    flat = not any(isinstance(t, tuple) for t in turns)
    if not flat and len(turns) > 1:
        return None
    k, kz, theta, moved, centre = 1.0, 1.0, 0.0, [0.0, 0.0, 0.0], None
    for op in ops:
        if op[0] == "shift":
            moved = [add(x, v) for x, v in zip(moved, op[1], strict=True)]
        elif op[3] is not None:
            if centre is None:  # where the point it turns about was before the edits written before the turn
                centre = [fold(c) for c in op[2]] if k * kz == 0 else [
                    mul(add(c, mul(-1.0, v)), 1 / s) for c, v, s in zip(op[2], moved, (k, k, kz), strict=True)]
            theta = add(theta, op[3]) if flat else op[3]
        else:
            L = np.asarray(op[1])
            if is_live(*L.reshape(-1)) or np.abs(L - np.diag((L[0, 0], L[0, 0], L[2, 2]))).max() > _TOL or (
                    not flat and abs(L[2, 2] - L[0, 0]) > _TOL):
                return None
            k, kz = k * float(L[0, 0]), kz * float(L[2, 2])
            moved = affine_vector(L, moved, op[2])
    return Composed(A, b, theta if flat else spin.Turn(*theta), centre, k, still=len(ops) == 1)


def _steps_at(m: Composed, r_of):
    """The map of a chain that turns and stretches, as it goes there."""
    from . import spin

    def step(L, turn, r):
        if L is not None:
            return straight(L, (0.0, 0.0, 0.0), lambda p: r)(1.0)[0], 0.0
        if isinstance(turn, _Within):
            M, a = step(None, turn.turn, r)
            return matmul3(matmul3(np.linalg.inv(turn.A), M), turn.A), a if np.linalg.det(turn.A) > 0 else mul(-1.0, a)
        if isinstance(turn, spin.Turn):
            return spin.matrix(turn.axis, mul(r, turn.angle)), 0.0
        return about_out(mul(r, turn)), mul(r, turn)

    goes = [add(x, y) for x, y in zip(affine_vector(m.A, m.centre, (0.0, 0.0, 0.0)), m.b, strict=True)]
    goes = [add(x, mul(-1.0, c)) for x, c in zip(goes, m.centre, strict=True)]

    def at(p):
        r = r_of(p)
        A, turned = np.identity(3), 0.0
        for L, turn in m.steps:
            M, a = step(L, turn, r)
            A, turned = matmul3(M, A), add(turned, a)
        return A, around(A, m.centre, [mul(r, d) for d in goes]), turned

    return at


def _in_start_frame(v) -> list:
    """The view's edits as maps of the scene as it stands at the chain's start. Manim
    applies an edit to points as the edits written before it left them, so a member's
    edit written after edits of the owners above it is `P^-1 m P`, `P` what those owners'
    edits did so far: their clips then carry the member through `P` as they move its
    frame. Refused where `P` can't be undone (a scale of 0, or by a length that may be 0)."""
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


def _check_edit(v) -> None:
    """At the author's line, the view's last edit in the start frame: refused
    there if it cannot be; nothing to do for a handle no owner holds."""
    prior = _owner_ops(v)
    if prior:
        _one_in_start_frame(v, v._ops[-1], prior)


def _conjugated(v, op, A, b, owner) -> tuple:
    """`op` as `P^-1 op P`, `P = x -> A x + b`: `A` numeric and invertible, or a size read
    at the start (diagonal, `_sized`) that the edit commutes with and that nothing is
    divided by (a read length may be 0)."""
    symbolic = A.dtype == object
    if not symbolic:
        if abs(np.linalg.det(A)) <= 1e-12 * float(np.max(np.abs(A))) ** 3:
            raise NotImplementedError(f"`.animate` edits {v._real!r} after its owner {owner!r} was collapsed (a "
                                      "scale of 0) in the same chain: the edit has no measure there; write the "
                                      "member's edit before the owner's, or as an animation of its own")
        Ai = np.linalg.inv(A)

    def sized():
        raise NotImplementedError(f"`.animate` edits {v._real!r} after its owner {owner!r} was sized by a length "
                                  "read at the start in the same chain: in the owner's coordinates the edit is "
                                  "divided by that length, which may be 0; write the member's edit before the "
                                  "owner's, or as an animation of its own")

    def back(x):  # A^-1 x
        if not any(_nonzero(c) for c in x):
            return [0.0, 0.0, 0.0]
        if symbolic:
            sized()
        return [_dot([Ai[i, j] for j in range(3)], x) for i in range(3)]

    if op[0] == "shift":
        return ("shift", back(op[1]), op[-1])
    L, about, turn = op[1], op[2], op[3]
    if symbolic:  # diagonal: a stretch along the axes commutes with it, a turn where it is even in the plane
        if any(_nonzero(A[i, j]) for i in range(3) for j in range(3) if i != j) \
                or (turn is not None and (_differs(A[0, 0], A[1, 1]) or isinstance(turn, tuple) and _differs(A[0, 0], A[2, 2]))) \
                or (turn is None and any(_nonzero(L[i, j]) for i in range(3) for j in range(3) if i != j)):
            sized()
        L2 = L
    else:
        from . import spin

        L2 = _matmul(_matmul(Ai, L), A)
        if L2.dtype != object:
            L2 = np.where(np.abs(L2) < 1e-12 * max(1.0, float(np.max(np.abs(L2)))), 0.0, L2)
        if turn is not None:
            turn = _turn_within(turn, A, Ai, spin)
    return ("affine", L2, back([add(about[i], -b[i]) for i in range(3)]), turn, op[-1])


def _turn_within(turn, A, Ai, spin):
    """`turn` in the coordinates that `A` takes to its own: the same or the other way round where `A` keeps the plane's
    shapes, about another axis where it keeps all, else as it lies there."""
    flat = not np.any(np.abs(A[2, :2]) > _TOL) and not np.any(np.abs(A[:2, 2]) > _TOL)
    if (isinstance(turn, float | int) or is_expr(turn)) and flat:
        g = A[:2, :2].T @ A[:2, :2]
        if abs(g[0, 1]) <= 1e-9 * abs(g[0, 0]) and abs(g[0, 0] - g[1, 1]) <= 1e-9 * abs(g[0, 0]):
            return turn if np.linalg.det(A[:2, :2]) > 0 else -turn  # through a mirror the turn runs the other way
    k = float(np.cbrt(np.linalg.det(A)))
    if k > 0 and np.abs(A @ A.T / k**2 - np.identity(3)).max() <= 1e-9 and not isinstance(turn, _Within):
        u = Ai @ np.array(turn.axis if isinstance(turn, spin.Turn) else (0.0, 0.0, 1.0))
        return spin.Turn(tuple(float(c) for c in u / np.linalg.norm(u)),
                         turn.angle if isinstance(turn, spin.Turn) else turn)
    return _Within(turn, A)


def _placement_changes(v, node, r_of) -> list[Change]:
    """What the composed map of the view's edits makes of where the node stands."""
    if v._ops and v._ops[0][0] == "ends":  # put_start_and_end_on, set_angle (V5): alone in its chain
        if _arc_of(v) is not None:
            _refuse_arc(v, "a line's ends set (`put_start_and_end_on`, `set_angle`)")
        return _ends_changes(v, node, r_of)
    if v._ops and v._ops[0][0] == "pose":  # `set(placement=...)`: in the node's own coordinates, alone in its chain
        from .pose import changes

        if _arc_of(v) is not None:
            _refuse_arc(v, "`set(placement=...)`")
        return changes(v, node, r_of)
    m = _composed(v)
    if (spun := _spun(v, node, m, r_of)) is not None:
        return spun
    chain, captured = v._vs.builder, v._vs.captured
    read = member_frame(node, captured, "`.animate`", v._real, call=_baked_call(v))
    if (arc := _arc_of(v)) is not None and not m.plane:
        _refuse_arc(v, "a turn in space")
    if arc is not None and (arcs := _arc_short(node, m.A, m.b, _local(m, read), arc, r_of, chain)) is not None:
        at, (short, own, above) = _arc_at(m.A, m.b, arc, r_of), arcs
    elif m.steps is not None:
        at, short, own, above = _steps_at(m, r_of), [], (), ()
    elif m.centre is None:
        at, (short, own, above) = straight(m.A, m.b, r_of), _lines_short(node, m.A, _local(m, read), r_of, chain)
    else:
        at, (short, own, above) = _turn_at(m, r_of), _turn_short(node, m, _local(m, read), r_of, chain, read)
    if read is not None:
        _on_plane("`.animate`", v._real, node, m.A, m.b, at, call=_baked_call(v), captured=captured)
    if own is None:  # a move, or a size, that is itself however the node stands
        return [replace(c, scene=at) for c in short] if HELD[0] else short  # which a thing in a hand asks (`rig.together`)
    return Form(node, at, short, own=own, above=above, plane=m.plane, captured=captured, chain=chain).changes()


def _spun(v, node, m: Composed, r_of) -> list[Change] | None:
    """The chain's changes where its turn is written on the node's `rotation` (`spin.py`): a turn out of the plane, and
    a turn about OUT of what is 3D, or stands turned out of the plane already or inside a mirror. None for any other."""
    from . import spin

    A, b, theta, centre, k, steps, still = m
    if centre is None or steps is not None:
        return None
    if not isinstance(theta, spin.Turn):
        if abs(float(A[2, 2]) - k) > _TOL * max(1.0, abs(k)) or spin.on_card(node) or not (
                spin.solid(node) or spin.tilted(node) or any(spin.tilted(n) or hand(n) < 0 for n in _chain(node))):
            return None
        centre, theta = [*_fixed(m)[0], 0.0], spin.Turn((0.0, 0.0, 1.0), theta)
    elif spin.on_card(node):
        raise NotImplementedError(f"`.animate` turns {v._real!r} out of the plane of the card it is drawn flat on, "
                                  "which draws what it holds flat: turn the card")
    if _arc_of(v) is not None:
        _refuse_arc(v, "a turn in space")
    e = [0.0] * 3 if still else [add(add(_dot(A[i], centre), b[i]), mul(-1.0, centre[i])) for i in range(3)]
    e = [0.0 if not is_expr(fold(x)) and abs(x) < 1e-12 else x for x in e]
    read = member_frame(node, v._vs.captured, "`.animate`", v._real, call=_baked_call(v))
    return spin.changes(node, read, theta.axis, centre, lambda p: mul(r_of(p), theta.angle),
                        (lambda p: add(1.0, r_of(p) * (k - 1))) if abs(k - 1) > _TOL else None,
                        (lambda p: [spin.mul(r_of(p), x) for x in e]) if any(map(_nonzero, e)) else None,
                        chain=v._vs.builder, captured=v._vs.captured)


def _local(m: Composed, read) -> list:
    """The move of the map where the node is drawn, in the frame `y -> W y + t` (`member_frame`, read at the clip's
    start). There the scene map is `y -> W^-1 A W y + W^-1((A - I) t + b)`, which is the same map with this move where
    `A` commutes with `W`; elsewhere it is written at length (`Form`). An owner that moves during the clip carries the
    member's change with it."""
    if read is None:
        return m.b
    (W, frame_t), A, out = read, m.A, list(m.b)
    if any(_not_one(A[i, i]) or (i != j and _nonzero(A[i, j])) for i in range(3) for j in range(3)):
        tf = frame_t()
        for i in range(3):
            for j in range(3):
                a = add(A[i, j], -1.0) if i == j else A[i, j]
                if _nonzero(a):
                    out[i] = add(out[i], a * tf[j])
    return _solve(W, out)


def _lines_short(node, A, b, r_of, chain) -> tuple:
    """Manim's straight lines, `b` where the node is drawn: a stretch of an upright node."""
    if any(_nonzero(A[i, j]) for i in range(3) for j in range(3) if i != j):
        return [], (), ()
    d = np.diag(A).copy()
    out = [Change(node, "translation", _translation_lines(d, b, r_of), chain=chain)]
    if not any(_not_one(x) for x in d):
        return out, None, None
    stretch, deepens = _differs(d[0], d[1]), _differs(d[0], d[2])
    out.append(Change(node, "scale", _scale_lines(d, r_of), stretches=stretch, chain=chain, deepens=not stretch and deepens))
    upright = (TURNED, LEANED) if stretch else (TILTED, DEEP) if deepens else ()
    return out, upright, upright


def _fixed(m: Composed, b=None, local_point=None) -> tuple:
    """`(c, e)`, both in the plane: a turn's fixed point and what is left, a move along a line."""
    A2, b = m.A[:2, :2], m.b if b is None else b
    if m.still:
        return (m.centre if local_point is None else local_point(m.centre))[:2], [0.0, 0.0]
    if not is_live(*A2.reshape(-1)) and abs(np.linalg.det(M := np.identity(2) - A2.astype(float))) > 1e-9:
        Minv = np.linalg.inv(M)
        return [add(Minv[i, 0] * b[0] if Minv[i, 0] else 0.0, Minv[i, 1] * b[1] if Minv[i, 1] else 0.0)
                for i in range(2)], [0.0, 0.0]
    c = (m.centre if local_point is None else local_point(m.centre))[:2]  # whole turns: about the first turn's point
    return c, [add(add(add(A2[i, 0] * c[0], A2[i, 1] * c[1]), b[i]), -c[i]) for i in range(2)]


def _turn_short(node, m: Composed, b, r_of, chain, read) -> tuple:
    """A turn about OUT of a node that lies in the plane, inside owners that keep its shapes."""
    k, kz, theta = m.k, float(m.A[2, 2]), m.theta
    c, e = _fixed(m, b, None if read is None else lambda p: _solve(read[0], [add(p[i], -read[1]()[i]) for i in range(3)]))
    b = [0.0, 0.0, 0.0] if m.still else b
    deepens = abs(kz - k) > _TOL * max(1.0, abs(k))
    out = [Change(node, "translation", _translation_turn(theta, k, kz, c, e, b[2], r_of), chain=chain),
           Change(node, "angle", lambda p, cur: (add(cur[0], r_of(p) * theta),), from_scene=True, chain=chain)]
    if abs(k - 1) > _TOL or abs(kz - 1) > _TOL:
        out.append(Change(node, "scale", _scale_lines(np.array([k, k, kz]), r_of), chain=chain, deepens=deepens))
    return out, (TILTED, DEEP) if deepens else (TILTED,), (TILTED, UNEVEN, LEANED)


def _turn_at(m: Composed, r_of):
    c, e = _fixed(m)
    kz = float(m.A[2, 2])

    def at(p):
        r = r_of(p)
        A = about_out(mul(r, m.theta), add(1.0, mul(r, m.k - 1)), add(1.0, mul(r, kz - 1)))
        return A, around(A, [*c, 0.0], None if m.still else [mul(r, x) for x in (*e, m.b[2])]), mul(r, m.theta)

    return at


def member_frame(node, captured: bool, what: str, subject, *, turns: bool = False, call=None):
    """The coordinates `node` is drawn in, where a map of the scene is written on the
    node's own transform (`.animate`'s lowering, and any animation that writes such a map
    on a member): None at the scene's root; else `(W, t)`, `W` the linear part of its
    parent's world transform (its columns) and `t()` its world translation less `W` times
    its own, what the engine places before the node's own transform (a glyph's origin, an
    item's slot) included, read once; both read at the clip's start where `captured`.

    Refused, naming `what` (the animation) and `subject`: a node inside another that no
    owner stands for; an owner collapsed by its base; and, for a map that is written only
    as a turn of the node's `angle` (`turns`: an arrow's parts), an owner that leans it, is
    stretched unevenly or turned out of the plane, and a node whose own `rotation` is
    turned. The bases are read; what a clip does before or beside the map is the compile's
    to weigh."""
    from .membership import _is_root

    held = in_hand(node)
    if held is None and (node.parent is None or _is_root(node.parent)):
        if turns:
            _unturned_by_itself(node, what, subject)
        return None
    chain = held_square(_chain(node))
    if any(getattr(n, _owner_attr(), None) is None for n in chain):
        raise NotImplementedError(f"{what} moves {subject!r}, whose node is drawn inside another's "
                                  f"({node.parent.type_name}), which no owner stands for: a move in the scene's "
                                  "coordinates through its transform is not available yet; animate the owner, or move "
                                  "the part before the timeline")
    for n in chain if turns else ():
        if stands(n) & {TILTED, UNEVEN, LEANED}:
            raise NotImplementedError(
                f"{what} turns {subject!r}, drawn inside {getattr(n, _owner_attr())!r}, which leans it, or is stretched "
                "unevenly or turned out of the plane: an arrow's parts are then no longer turned and sized evenly there; "
                "animate the owner, or turn the arrow before the timeline")
    _uncollapsed(what, subject, chain)
    if turns:
        _unturned_by_itself(node, what, subject)
    W = _world_linear(node.parent if held is None else held, captured)
    return W, _frame_place(node, W, captured)


class _frame_place:
    """What `member_frame` calls `t`, read when it is first asked for."""

    def __init__(self, node, W, captured: bool):
        self.node, self.W, self.captured, self.t = node, W, captured, None

    def __call__(self) -> list:
        if self.t is None:
            world = [self.node.read_world(12 + i, captured=self.captured) for i in range(3)]
            own = [self.node.read("translation", i, captured=self.captured) for i in range(3)]
            self.t = [add(world[i], -_dot([self.W[j][i] for j in range(3)], own)) for i in range(3)]
        return self.t


def _on_plane(what, subject, node, A, b, at, *, call=None, captured: bool = True) -> None:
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
    if all(not _nonzero(A[i, j]) if i != j else not _differs(A[i, i], A[0, 0]) for i in range(3) for j in range(3)):
        return  # an even size
    for p in (.37, 1.):  # on its way, and at its end
        row = [fold(_dot_mul(n, [fold(x) for x in at(p)[0] @ np.asarray(W[:, j], dtype=object)])) for j in range(2)]
        if any(is_expr(x) or abs(x) > 1e-9 for x in row):
            refuse("by a turn or a stretch that is not along it")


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
    from palladion.core.properties import LINEAR, linear_part

    from .frame import authored

    path = []
    while node is not None:
        path.append(node)
        node = node.parent
    W, t = np.identity(3), np.zeros(3)
    for n in reversed(path):
        lin = [authored(n, name) for name in LINEAR]
        if any(isinstance(x, FromCurrent) for x in lin):
            return None, None
        q, ang, lean, sc = ([fold(c) for c in (x if isinstance(x, (tuple, list)) else (x,))] for x in lin)
        if not all(isinstance(c, (int, float)) for c in (*q, *ang, *lean, *sc)):
            return None, None
        tr = authored(n, "translation")
        if t is not None:
            tv = None if isinstance(tr, FromCurrent) else [fold(c) for c in tr]
            t = (t + W @ np.array(tv, dtype=float)) if tv is not None and all(
                isinstance(c, (int, float)) for c in tv) else None
        W = W @ np.array(linear_part(q, ang[0], lean, sc))
    return W, t


def _ends_changes(v, node, r_of) -> list[Change]:
    """`put_start_and_end_on` (V5): the ends `A0`, `B0` captured at the start travel on
    straight lines to `A1`, `B1`, and the node follows by the similarity `x -> q x + c` of
    the plane (complex `q`) that carries `A0`, `B0` to them at each instant: its
    translation mapped, its angle turned by `arg q`, its scale times `|q|` in the plane;
    depth moves with the start. Ends that coincide at the start (collapsed by an earlier
    scale of 0) give the identity, not a division by zero."""
    frame = member_frame(node, v._vs.captured, "`.animate`", v._real, call=_baked_call(v))
    ends = given = v._ops[0][1:5]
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
    from palladion import expr as X

    chain, similarity = v._vs.builder, _between_ends(ends, r_of)

    def at(p, scene=_between_ends(given, r_of)):
        qr, qi, cx, cy, dz = scene(p)
        return np.array([[qr, mul(-1.0, qi), 0.0], [qi, qr, 0.0], [0.0, 0.0, 1.0]], dtype=object), [cx, cy, dz], 0.0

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

    return Form(node, at, [Change(node, "translation", translation, chain=chain, places=True),
                           Change(node, "angle", angle, from_scene=True, chain=chain, places=True),
                           Change(node, "scale", scale, chain=chain, places=True)],
                own=(TILTED, DEEP), above=(TILTED, UNEVEN, LEANED), captured=v._vs.captured, chain=chain).changes()


def _between_ends(ends, r_of):
    """The similarity `x -> q x + c` and the move in depth, at each progress."""
    from palladion import expr as X

    a0, b0, a1, b1 = ends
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

    return similarity


def _chain(node) -> list:
    """The nodes above `node` below the scene's root (all of them when the top is not on
    the scene yet)."""
    from .membership import _is_root

    out, n = [], node.parent
    while n is not None and not _is_root(n):
        out.append(n)
        n = n.parent
    return out


def hand_of(node):
    """The group in which a hand has `node`, or what that is drawn inside, at some time of the film; or None."""
    return next((of for n in (node, *_chain(node)) if (of := in_hand(n)) is not None), None)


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


def _unturned_by_itself(node, what, subject) -> None:
    """A turn about the scene's OUT is a turn of the node's `angle` only where its own
    `rotation` (its base; a clip's is the compile's to refuse) is not turned."""
    q = own_linear(node, "rotation")
    if any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
        raise NotImplementedError(f"{what} turns {subject!r} about the scene's OUT, whose node is turned by its own "
                                  "`rotation`: its `angle` turns it about its own axis, not the scene's, and a turn "
                                  "about the scene's axis is not available for it yet")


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


def _arc_at(A, b, arc: float, r_of):
    """`x -> A x + b` along Manim's arcs (`path_along_arc`, utils/paths.py of 0.20.1): each point
    `p` goes to its image `q` along the arc of angle `arc` about OUT through both, its centre
    `p + (q - p) w`, `w = (1 + i cot(arc/2)) / 2` (1/2 at a half turn), so at progress `a` it is
    at `p + (q - p) w (1 - e^(i a arc))`: with `C` that factor as a map of the plane,
    `I + C (A - I)` and `C b`. The arc turns about OUT, so depth stays where it is, as in Manim (whose
    arc keeps each point's z throughout, the end included)."""
    from palladion import expr as X

    A, q = np.asarray(A), 0.0 if abs(arc) == math.pi else 1.0 / math.tan(arc / 2)  # Manim adds no offset at a half turn

    def at(p):
        t = mul(r_of(p), arc)
        u, w = add(1.0, mul(-1.0, X.cos(t))), mul(-1.0, X.sin(t))
        cr, ci = mul(0.5, add(u, mul(-q, w))), mul(0.5, add(w, mul(q, u)))

        def along(x, y):
            return add(mul(cr, x), mul(-1.0, mul(ci, y))), add(mul(ci, x), mul(cr, y))

        columns = [along(*(add(A[i, j], -float(i == j)) for i in (0, 1))) for j in range(3)]
        out = np.array([[add(columns[j][i], float(i == j)) for j in range(3)] for i in (0, 1)] + [[0.0, 0.0, 1.0]], dtype=object)
        return out, [*along(b[0], b[1]), 0.0], 0.0

    return at


def _arc_short(node, A, scene_b, b, arc: float, r_of, chain) -> tuple | None:
    """`_arc_at` where the map's plane part is a similarity `k e^(i phi)` (a move, a turn, an even scale), `b` where the
    node is drawn (`scene_b` in the scene): in complex numbers that is `m p + n`, with `m = 1 + (a - 1) w (1 - e^(i a arc))` and
    `n = b w (1 - e^(i a arc))`: a similarity at every instant, the node's translation mapped by it, its angle turned by
    `arg m` and its scale times `|m|` in the plane. None where nothing moves in the plane."""
    from palladion import expr as X

    A2 = A[:2, :2]
    if A.dtype == object:
        return [], (), ()
    ar, ai = float(A2[0, 0]), float(A2[1, 0])
    tol = 1e-9 * max(1.0, abs(ar), abs(ai))
    if abs(A2[1, 1] - ar) > tol or abs(A2[0, 1] + ai) > tol or np.any(np.abs(A[:2, 2]) > _TOL):
        return [], (), ()
    q = 0.0 if abs(arc) == math.pi else 1.0 / math.tan(arc / 2)  # Manim adds no offset at a half turn
    gr, gi = 0.5 * ((ar - 1.0) - ai * q), 0.5 * ((ar - 1.0) * q + ai)  # (a - 1) w
    hr = add(0.5 * b[0] if _nonzero(b[0]) else 0.0, -0.5 * q * b[1] if _nonzero(b[1]) and q else 0.0)  # b w
    hi = add(0.5 * b[1] if _nonzero(b[1]) else 0.0, 0.5 * q * b[0] if _nonzero(b[0]) and q else 0.0)
    moves = abs(ar - 1.0) > _TOL or abs(ai) > _TOL
    if not moves and not (_nonzero(scene_b[0]) or _nonzero(scene_b[1])):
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
        def angle(p, cur):
            mr, mi, _, _ = similarity(p)
            return (add(cur[0], X.arctan2(mi, mr)),)

        def scale(p, cur):
            mr, mi, _, _ = similarity(p)
            k = X.sqrt(add(mr * mr, mi * mi))
            return (cur[0] * k, cur[1] * k, cur[2])

        out.append(Change(node, "angle", angle, from_scene=True, chain=chain))
        out.append(Change(node, "scale", scale, chain=chain, deepens=True))
    return out, (TILTED, DEEP) if moves else (), (TILTED, UNEVEN, LEANED)  # a move too: how far it goes aside is a turn in the scene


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
