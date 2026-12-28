"""A turn of the scene about any axis, written on a node's own transform: what `.animate.rotate(angle, axis)`, `Rotate`
and `Rotating` move a 3D object by, at the scene's root or drawn inside owners (a model's part, an arrow's tip).

At progress `p` a point goes to `c + f(p) R(u, phi(p)) (x - c) + s(p)`: turned about the axis `u` through `c`, scaled by
one factor and moved. A node holds `T · R · Rz(angle) · S`, so the turn goes on `R`, whatever way the node stands
already, and the factor on `S`. Inside owners the axis, the point and the move are taken into the coordinates the
node is drawn in, read when the animation starts; there it is the same turn as long as no owner stretches unevenly or
leans, and is written at length where one may (`form.Form`)."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.timeline.animation import Change

from .form import LEANED, STRETCHED, Form, around
from .frame import add, affine_vector, is_live, matrix_quaternion, mul, multiplied, solid, tilted, turned  # noqa: F401
from .values import fold, is_expr

_TOL = 1e-12


class Turn(NamedTuple):
    """A turn in a chain about an axis other than OUT."""

    axis: tuple
    angle: float


def composed(ops) -> tuple | None:
    """The map `x -> A x + b` of a chain that turns out of the plane, with its turn, the point it turns about as it
    stands at the start, and its factor. Turns about one axis add up; turns about several are the one turn that leaves
    the object as they do, the short way round. None where it also stretches."""
    k, R, b = 1.0, np.identity(3), [0.0, 0.0, 0.0]
    centre, turns = None, []
    for op in ops:
        if op[0] == "shift":
            b = [add(b[i], op[1][i]) for i in range(3)]
            continue
        L, about, turn = op[1], op[2], op[3]
        if turn is None:
            if np.abs(L - L[0, 0] * np.identity(3)).max() > _TOL * max(1.0, abs(L[0, 0])):
                return None
            k *= float(L[0, 0])
        else:
            turns.append(turn if isinstance(turn, Turn) else Turn((0.0, 0.0, 1.0), turn))
            if centre is None:  # where the point it turns about was before the edits written before the turn
                centre = [fold(c) for c in about] if k == 0 else _linear(
                    R.T / k, [add(about[i], mul(-1.0, b[i])) for i in range(3)])
            R = L @ R
        b = affine_vector(L, b, about)
    return k * R, b, _one(turns, R), centre, k


def _one(turns, R) -> Turn:
    first = np.array(turns[0].axis)
    along = [float(np.dot(first, t.axis)) for t in turns]
    if all(abs(abs(c) - 1.0) < 1e-12 for c in along):
        return Turn(turns[0].axis, sum(math.copysign(t.angle, t.angle * c) for t, c in zip(turns, along)))
    x, y, z, w = matrix_quaternion(R)
    if w < 0:
        x, y, z, w = -x, -y, -z, -w
    s = math.sqrt(x * x + y * y + z * z)
    if s < _TOL:
        return Turn(turns[0].axis, 0.0)
    return Turn((x / s, y / s, z / s), 2 * math.atan2(s, w))


def _dot(p, q):
    out = 0.0
    for x, y in zip(p, q, strict=True):
        out = add(out, mul(x, y))
    return out


def _linear(M, v) -> list:
    return [_dot([float(c) if abs(c) > 1e-15 else 0.0 for c in row], v) for row in M]


def _deep(h) -> bool:
    return hasattr(h, "_has_depth") and h._has_depth()


def lie_flat(h, turned: bool = True) -> None:
    """Before what numbers have tilted is `turned` in space by a play, or where its node holds a turn in space already, as a
    copy's does that was made after such a play: see `stand_apart`. Where a play that turns it in no such
    way, or a line that has it go by a value, has taken its points as they are, they stay so."""
    from .handle import settling

    if not _deep(h) or h.__dict__.get("_points_taken"):
        return
    if turned or tilted(h.node):
        with settling():
            h._lie_flat()
    else:
        h._points_taken = True


def stand_apart(handles, items) -> None:
    """Before the timeline is compiled. A path keeps a tilt made by numbers in its points, and its node draws their x and y:
    where something turns it out of the picture's plane, or what holds it, the tilt goes onto the node, whose turn the
    clips go on from."""
    from .lowering import _chain
    from .membership import in_hand

    deep = [h for h in handles if _deep(h)]
    if not deep:
        return
    turned = {id(m.node) for h in (*(h for it in items for h in it._turns_in_space()), *(
        h for h in handles if h.__dict__.get("_updaters"))) for m in h.get_family()}
    for h in deep:
        # A hand may tilt what it has, and what is attached to something goes with that.
        if in_hand(h.node) is not None or any(id(n) in turned or tilted(n) for n in (h.node, *_chain(h.node))) or getattr(h, "_stands_high", False):
            lie_flat(h)


def refuse_deep(handles, tilters) -> None:
    """Once the clips are written: a path that is left with a depth, and that one of `tilters(node)` turns or leans out of the
    picture's plane, which would be drawn squashed."""
    from .lowering import _chain

    for h in handles:
        if _deep(h):
            for n in (h.node, *_chain(h.node)):
                for item in tilters(n):
                    raise NotImplementedError(
                        f"{type(item).__name__} at {item.site[0]}:{item.site[1]} turns {h!r} out of the picture's plane, and "
                        "numbers had tilted it before, which gives its points a depth that a drawing in the picture has not"
                        + (". Have a value turn it from the start, `x.rotate(turn.value, axis=...)` with a "
                           "`turn = P.ValueTracker(angle)` in the place of that number, and play "
                           "`turn.animate.set_value(...)`" if h._in_one_plane() else
                           ": they lie in no one plane. Make it a Curve3D"))


def on_card(node) -> bool:
    """Whether it is drawn flat on a card that stands in the world, where only the card can tilt."""
    from .embed import _card_above, _draws_flat

    return _card_above(node) is not None and _draws_flat(node)


def _hand(W):
    """-1 where the owners mirror what they draw, else 1: seen in a mirror a turn runs the other way."""
    det = fold(_dot(W[0], [add(mul(W[1][(i + 1) % 3], W[2][(i + 2) % 3]),
                               mul(-1.0, mul(W[1][(i + 2) % 3], W[2][(i + 1) % 3]))) for i in range(3)]))
    return X.where(det < 0.0, -1.0, 1.0) if is_expr(det) else -1.0 if det < 0 else 1.0


def matrix(axis, angle) -> np.ndarray:
    if is_live(*axis):  # found as the animation starts (`turn_to`)
        c, s = X.cos(angle), X.sin(angle)
        less = add(1.0, mul(-1.0, c))
        x, y, z = axis
        return np.array([[add(mul(mul(a, b), less), c if i == j else 0.0) for j, b in enumerate(axis)] for i, a in enumerate(axis)], dtype=object) + \
            np.array([[0.0, mul(-1.0, mul(z, s)), mul(y, s)], [mul(z, s), 0.0, mul(-1.0, mul(x, s))], [mul(-1.0, mul(y, s)), mul(x, s), 0.0]], dtype=object)
    return np.asarray(turned([float(x) for x in axis], angle))


def changes(node, read, axis, centre, phi, factor=None, slide=None, *, chain=None, captured=True) -> list[Change]:
    """`node`'s part of the turn by `phi(p)` about `axis` through `centre` (both of the scene), times `factor(p)`, and
    moved by `slide(p)`, a vector. `read` is `lowering.member_frame`'s: None at the scene's root."""
    axis = [fold(x) for x in axis]
    if read is None:
        u, c, taken = axis, list(centre), lambda v: v
    else:
        from .lowering import _solve

        W, frame_t = read
        hand = _hand(W)
        u = [mul(hand, _dot(W[j], axis)) for j in range(3)]  # W is a turn times a factor, or mirrored
        if any(is_expr(fold(x)) for x in u):
            size = X.sqrt(add(add(mul(u[0], u[0]), mul(u[1], u[1])), mul(u[2], u[2])))
            u = [mul(x, 1.0 / X.maximum(size, 1e-30)) for x in u]
        t = frame_t()
        c = _solve(W, [add(centre[i], mul(-1.0, t[i])) for i in range(3)])
        taken = lambda v: _solve(W, v)  # noqa: E731

    def translation(p, cur):
        a, f = phi(p), 1.0 if factor is None else factor(p)
        d = [add(cur[i], mul(-1.0, c[i])) for i in range(3)]
        sn, less = X.sin(a), add(X.cos(a), -1.0)
        cross = [add(mul(u[1], d[2]), mul(-1.0, mul(u[2], d[1]))), add(mul(u[2], d[0]), mul(-1.0, mul(u[0], d[2]))),
                 add(mul(u[0], d[1]), mul(-1.0, mul(u[1], d[0])))]
        along = _dot(u, d)
        s = [0.0, 0.0, 0.0] if slide is None else taken(slide(p))
        out = []
        for i in range(3):  # what the turn adds, so that no turn at all leaves `cur` exactly
            turned = add(mul(less, add(d[i], mul(-1.0, mul(u[i], along)))), mul(sn, cross[i]))
            grown = 0.0 if factor is None else mul(add(f, -1.0), d[i])
            out.append(add(add(cur[i], add(grown, mul(f, turned))), s[i]))
        return tuple(out)

    def rotation(p, cur):
        half = mul(0.5, phi(p))
        s = X.sin(half)
        return tuple(multiplied((mul(s, u[0]), mul(s, u[1]), mul(s, u[2]), X.cos(half)), cur))

    from .lowering import _chain

    out_way = not is_live(*axis) and abs(abs(float(axis[2])) - 1.0) < _TOL
    level = out_way and not any(map(tilted, (node, *_chain(node))))
    out = [Change(node, "translation", translation, chain=chain),
           Change(node, "rotation", rotation, rigid=read is not None, level=level, chain=chain)]
    if factor is not None:
        out.append(Change(node, "scale", lambda p, cur: tuple(mul(s, factor(p)) for s in cur), chain=chain))

    def at(p):
        a, k = phi(p), 1.0 if factor is None else factor(p)
        A = matrix(axis, a)
        A = A if factor is None else np.array([[mul(k, x) for x in row] for row in A], dtype=object)
        return A, around(A, centre, None if slide is None else slide(p)), mul(float(axis[2]), a) if out_way else 0.0

    return Form(node, at, out, above=(STRETCHED, LEANED), plane=out_way, captured=captured, chain=chain).changes()
