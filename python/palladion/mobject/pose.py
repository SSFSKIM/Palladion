"""`x.placement`: where an object stands, how it is turned and how large, as a line of the script finds it. Given back,
`x.animate.set(placement=home)`, it undoes whatever moved the object since, however often and about whatever point.

An object's place, turn and size are its own: its node's transform, in what holds it. So nothing is measured, and what
has changed inside the object meanwhile stays as it is. A group has none of its own, and gives those of what it holds.

What a placement is for is one drawing, wherever it is: the object itself, a copy of it, or a shape alike, whatever
place, turn and size its author gave that. Points an author edited since are taken into the target (`_since`)."""

from __future__ import annotations

import contextlib
import math
from functools import partial
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import LINEAR, PLACING
from palladion.expr import call_site
from palladion.timeline.animation import Change

from .frame import _decompose, add, is_live, less, matmul3, matrix, mul, quaternion_matrix
from .values import fold, is_expr

_UNTURNED = (0.0, 0.0, 0.0, 1.0)
_NEAR = 1e-6


class _Part(NamedTuple):
    """What a placement holds of one node: the values of its transform (`PLACING`), and what is drawn under it."""

    handle: object
    outline: object
    at: dict
    middle: tuple  # where the middle of the whole object was, in the node's own coordinates


class Pose:
    """An object's `placement`: give it to `set(placement=...)`."""

    def __init__(self, of, parts: list, site):
        self._of, self._parts, self._site = of, parts, site

    def __repr__(self) -> str:
        return f"the placement of {self._of!r} at {self._site[0]}:{self._site[1]}"


def taken(h) -> Pose:
    """`h.placement`, at the script's line."""
    from palladion.mobject import plain_reads

    from .handle import is_view

    if is_view(h):
        raise TypeError(f"the placement of {h._real!r} is what it is on a line of the script: write "
                        "`home = mob.placement` there, then `mob.animate.set(placement=home)`")
    middle = None
    with contextlib.suppress(NotImplementedError, TypeError):  # of a turned text
        middle = h.get_center()  # refused here where what the plays did to it is not known
    with plain_reads.Off():
        carriers = h._carriers()
        places = [{p: _numbers(_now(m).node.base(p)) for p in PLACING} for m in carriers]
        if middle is None:
            middle = [sum(x) / len(places) if not is_live(*x) else 0.0 for x in zip(*(at["translation"] for at in places))]
        parts = [_Part(m, _outline(m), at, _middle(m, at, middle, alone=len(carriers) == 1))
                 for m, at in zip(carriers, places, strict=True)]
    return Pose(h, parts, call_site())


def _now(m):
    """`m` as the plays so far have left it."""
    from palladion.mobject import plain_reads

    state = plain_reads.HOOK[0]
    return m if state is None else state.state(m)


def _numbers(v) -> tuple:
    return tuple(fold(x) for x in (v if isinstance(v, tuple) else (v,)))


def _outline(m):
    from .typeset import Typeset
    from .vmobject import VMobject

    if isinstance(m, Typeset):
        return m.node.source
    return m._pts if isinstance(m, VMobject) else None


def _middle(m, at, middle, *, alone: bool) -> tuple:
    """The point about which it is seen to turn on its way: of a group the group's middle, so that its members keep
    together; where that is not known, its own origin."""
    from .membership import owner_of
    from .typeset import Typeset

    outline = _outline(m)
    if alone and isinstance(m, Typeset):  # its ink's, however it is turned
        with contextlib.suppress(NotImplementedError):  # bent
            x0, y0, x1, y1 = m.ink_box()
            return (x0 + x1) / 2, (y0 + y1) / 2, 0.0
    if is_live(*(v for p in LINEAR for v in at[p])):
        return 0.0, 0.0, 0.0
    if alone and isinstance(outline, np.ndarray) and outline.dtype != object and len(outline):
        return tuple(float(v) for v in (outline.min(axis=0) + outline.max(axis=0)) / 2)
    if owner_of(m) is not None or is_live(*middle, *at["translation"]) or not all(at["scale"]):
        return 0.0, 0.0, 0.0
    M = np.asarray(_linear(at), dtype=float)
    return tuple(float(v) for v in np.linalg.solve(M, np.asarray(middle, dtype=float) - np.array(at["translation"], dtype=float)))


def _linear(at) -> np.ndarray:
    """The matrix of a turn, a lean and a size, numbers or values."""
    q, (a,), (xy, xz, yz), s = at["rotation"], at["angle"], at["skew"], at["scale"]
    c, n = (X.cos(a), X.sin(a)) if is_expr(a) else (math.cos(a), math.sin(a))
    M = np.array([[c, mul(-1.0, n), 0.0], [n, c, 0.0], [0.0, 0.0, 1.0]], dtype=object)
    if is_live(*q) or any(q[:3]):
        M = matmul3(matrix(q) if is_live(*q) else quaternion_matrix(q), M)
    if is_live(xy, xz, yz) or any((xy, xz, yz)):
        M = matmul3(M, np.array([[1.0, xy, xz], [0.0, 1.0, yz], [0.0, 0.0, 1.0]], dtype=object))
    return matmul3(M, np.diag(np.array(s, dtype=object)))


def _parted(M) -> dict:
    """The turn, the lean and the size that make the numbers `M`."""
    try:
        q, angle, scale = _decompose(M, "set(placement=...)")
        return {"rotation": q, "angle": (angle,), "skew": (0.0, 0.0, 0.0), "scale": scale}
    except TypeError:  # it leans
        Q, U = np.linalg.qr(M)
        side = np.sign(np.diag(U)) * (1.0, 1.0, np.linalg.det(Q) * np.prod(np.sign(np.diag(U))))  # `Q` is to be a turn
        Q, U = Q * side, U * side[:, None]
        size = np.diag(U)
        q, angle, _ = _decompose(Q, "set(placement=...)")
        return {"rotation": q, "angle": (angle,), "skew": tuple(float(U[i, j] / size[j]) for i, j in ((0, 1), (0, 2), (1, 2))),
                "scale": tuple(size.tolist())}


def _dot(M, v) -> list:
    out = []
    for row in M:
        total = 0.0
        for a, b in zip(row, v, strict=True):
            total = add(total, mul(a, b))
        out.append(total)
    return out


# -- where each part of an object is to go -------------------------------------------------------

def _targets(real, pose) -> list:
    """`(a part's handle, its target)`, for a member that came into the group since `(its handle, None)`: it goes as the
    first of the others does."""
    if not isinstance(pose, Pose):
        raise TypeError(f"placement= takes a placement, `home = mob.placement`, not {pose!r}: to a point or an object it is "
                        "`move_to`, into an area `place_in`")
    carriers, held = real._carriers(), {id(p.handle): p for p in pose._parts}
    if any(id(m) in held for m in carriers):
        return [(m, _since(m, held[id(m)]) if id(m) in held else None) for m in carriers]
    if not carriers or len(carriers) != len(pose._parts):
        raise _unlike(real, pose)
    return [(m, _since(m, _alike(m, p, real, pose))) for m, p in zip(carriers, pose._parts)]


def _alike(m, part, real, pose):
    """The placement of another object's part, for one drawn as it is."""
    from .membership import owner_of
    from .vmobject import VMobject

    mine, other = _outline(m), part.outline
    if owner_of(m) is not owner_of(part.handle):
        raise ValueError(f"set(placement=...): {m!r} and {part.handle!r} are not in one group, so where the one stands is "
                         "not where the other would: take the placement of a copy, `mob.copy().placement`")
    alike = [type(x) for x in m.get_family()] == [type(x) for x in part.handle.get_family()] and (
        len(mine) == len(other) if isinstance(m, VMobject) else mine == other)
    if not alike:
        raise _unlike(real, pose)
    if is_live(*(v for p in PLACING for v in part.at[p])):
        raise ValueError(f"set(placement=...): {part.handle!r} follows a value, and {m!r} would not: to where it is as the "
                         "animation starts, `a.animate.move_to(b)`")
    if isinstance(mine, str) and (k := part.handle.node.style.font_size / m.node.style.font_size) != 1:
        part = part._replace(at={**part.at, "scale": tuple(mul(k, s) for s in part.at["scale"])},
                             middle=tuple(c / k for c in part.middle))
    return part


def _unlike(real, pose) -> ValueError:
    return ValueError(f"set(placement=...): {real!r} and {pose._of!r} are two drawings, and a turn and a size are those of one: "
                      "`a.animate.match_height(b).move_to(b)` puts one where the other is, as high")


def _since(m, part) -> _Part:
    """`part` for the points its path has now: what its author's edits did to them since is taken off again."""
    now, then = _outline(m), part.outline
    if not isinstance(then, np.ndarray) or now is then or not len(now):
        return part
    if now.dtype == object or then.dtype == object:
        if now.shape == then.shape and all(a is b or not is_live(a, b) and a == b for a, b in zip(now.flat, then.flat)):
            return part
        raise ValueError(f"set(placement=...): the outline of {m!r} follows a value and has been edited since: take its "
                         "placement after the edit")
    if now.shape == then.shape and np.allclose(now, then, atol=1e-12):
        return part
    fit = _map(now, then) if now.shape == then.shape else None
    if fit is None and part.handle is m:
        raise ValueError(f"set(placement=...): the points of {m!r} have been changed since its placement was taken, and not "
                         "by a move, a turn or a size: take the placement after that")
    if fit is None:
        raise ValueError(f"set(placement=...): {m!r} is another shape than {part.handle!r}, so no place, turn and size make "
                         "it stand as that does: `a.animate.match_height(b).move_to(b)` puts one where the other is")
    L, b = fit
    if is_live(*(v for p in LINEAR for v in part.at[p])):
        raise ValueError(f"set(placement=...): {m!r} is turned or sized by a value and has been edited since: take its "
                         "placement after the edit")
    M = np.asarray(_linear(part.at), dtype=float)
    at = {"translation": tuple(add(t, v) for t, v in zip(part.at["translation"], (M @ b).tolist())), **_parted(M @ L)}
    return _Part(m, now, at, tuple(np.linalg.solve(L, np.array(part.middle) - b).tolist()))


def _map(now, then) -> tuple | None:
    """The linear map and the move that take the points `now` to `then`: a turn and one size where that does it, else any
    that lies in the plane; None where there is none."""
    p, q = now - now.mean(axis=0), then - then.mean(axis=0)
    size, near = float((p ** 2).sum()), _NEAR * max(1.0, float(np.abs(then).max()))
    if size < 1e-18:
        return None
    if max(np.ptp(now[:, 2]), np.ptp(then[:, 2])) <= near:
        w = np.vdot(p[:, 0] + 1j * p[:, 1], q[:, 0] + 1j * q[:, 1]) / size
        maps = [np.array([[w.real, -w.imag, 0.0], [w.imag, w.real, 0.0], [0.0, 0.0, abs(w)]])]
        if np.linalg.matrix_rank(p[:, :2], tol=near) == 2:
            A = np.identity(3)
            A[:2, :2] = np.linalg.lstsq(p[:, :2], q[:, :2], rcond=None)[0].T
            maps.append(A)
    elif np.linalg.matrix_rank(p, tol=near) == 3:
        maps = [np.linalg.lstsq(p, q, rcond=None)[0].T]
    else:
        return None
    for L in maps:
        b = then.mean(axis=0) - L @ now.mean(axis=0)
        if np.abs(now @ L.T + b - then).max() <= near and abs(np.linalg.det(L)) > 1e-12:
            return L, b
    return None


# -- before the film ---------------------------------------------------------------------------

def give(h, pose) -> None:
    """`h.set(placement=pose)`: an edit of the object as it is made."""
    from .handle import _guard_edit
    from .slots import note_edit

    targets, edits, first = _targets(h, pose), [], None
    for m, _ in targets:  # asked first: where it stands before the film may be the very place, and nothing to write
        _guard_edit(m)
    for m, target in targets:
        if target is None:
            edits.append((m, None, None))
            continue
        now = {p: _numbers(m.node.current(p)) for p in PLACING}
        L = np.identity(3)
        if any(not _same(a, b) for p in LINEAR for a, b in zip(now[p], target.at[p])):
            if is_live(*(v for at in (now, target.at) for p in PLACING for v in at[p])):
                raise ValueError(f"set(placement=...): {m!r} follows a value and has been turned or sized since: give it back "
                                 "its turn and size by hand")
            M, T = (np.asarray(_linear(at), dtype=float) for at in (now, target.at))
            L = T @ np.linalg.inv(M)
        v = [less(t, x) for t, x in zip(target.at["translation"], _dot(L, now["translation"]))]
        edits.append((m, L, v))
        first = first or (L, v)
    for m, L, v in edits:
        L, v = (L, v) if L is not None else first
        if np.abs(L - np.identity(3)).max() > 1e-12:
            note_edit(m, partial(m._affine_own, lambda points, L=L: points @ L.T, L, np.zeros(3)), L=L)
        if any(is_expr(x) or abs(x) > 1e-12 for x in v):
            v = np.array(v, dtype=object if is_live(*v) else float)
            note_edit(m, partial(m._shift_own, v), v)


def _same(a, b) -> bool:
    return a is b or not is_expr(a) and not is_expr(b) and abs(a - b) < 1e-12


# -- in motion ----------------------------------------------------------------------------------

def record(view, pose) -> None:
    """`mob.animate.set(placement=pose)`."""
    from .animate import _SEQ

    chain, views, real = view._vs.builder, view._vs, view._real
    given = chain.__dict__.setdefault("_poses", [])
    again = chain.__dict__.get("_poses_again")
    # Recorded again on what the script's state has for its objects: the targets the author's line found.
    if again is not None:
        targets = [(m, t) for m, (_, t) in zip(real._carriers(), again[len(given)], strict=True)]
    else:
        targets = _targets(real, pose)
    given.append(targets)
    lead = next((m, t) for m, t in targets if t is not None)
    for m, target in targets:
        v = views.view(m)
        if v._ops:
            raise NotImplementedError(f"`.animate` moves {real!r} before `set(placement=...)` in one chain, which would put it "
                                      "back whatever that did: leave the move out, or write it as an animation of its own")
        v._ops.append(("pose", target, lead, next(_SEQ)))


def changes(v, node, r_of) -> list[Change]:
    """The changes of `node`'s transform: its size and its turn, the short way round, about a middle that goes straight."""
    _, target, (first, there), _ = v._ops[0]
    chain, captured = v._vs.builder, v._vs.captured
    if target is None:
        return _along(v, node, first.node, there, r_of)
    way = _Way(node, target, r_of, captured)
    props = ["translation", "angle", "scale", *["rotation"] * way.turned, *["skew"] * way.leans]
    there = fold(r_of(1.0)) == 1.0  # it ends there, wherever it comes from: known also where that is not
    return [Change(node, p, getattr(way, p), chain=chain, places=True, keeps=tuple(filter(is_expr, target.at[p])),
                   destination=tuple(target.at[p]) if there and not is_live(*target.at[p]) else None) for p in props]


class _Way:
    """How a node goes from where it is as the animation starts to `target`."""

    def __init__(self, node, target, r_of, captured):
        from .frame import solid

        self.node, self.r_of, self.to, self.middle = node, r_of, target.at, target.middle
        self.now = {p: tuple(node.read(p, i, captured=captured) for i in range(getattr(type(node), p).components))
                    for p in PLACING}
        self.turned = solid(node) or self._may_be_any("rotation")  # in space
        self.leans = self._may_be_any("skew")
        if not self.turned:
            self.now["rotation"] = _UNTURNED
        if not self.leans:
            self.now["skew"] = 0.0, 0.0, 0.0

    def _may_be_any(self, prop) -> bool:
        """Whether any of the first three of `prop` may be other than 0, now or at the end."""
        return bool(self.node.clips(prop)) or any(is_expr(x) or abs(x) > 1e-12 for at in (
            self.to[prop], _numbers(self.node.base(prop))) for x in at[:3])

    def _between(self, p, prop, cur):
        r = self.r_of(p)
        return tuple(add(c, mul(r, less(t, c))) for c, t in zip(cur, self.to[prop], strict=True))

    def scale(self, p, cur):
        return self._between(p, "scale", cur)

    def skew(self, p, cur):
        return self._between(p, "skew", cur)

    def angle(self, p, cur):
        """It ends on the target's own angle, and starts whole turns from where it is, the nearest way."""
        off = less(cur[0], self.to["angle"][0])
        off = less(off, mul(math.tau, X.floor(add(off / math.tau, .5))))
        return (add(self.to["angle"][0], mul(less(1.0, self.r_of(p)), off)),)

    def rotation(self, p, cur):
        r, to = self.r_of(p), self.to["rotation"]
        same = 0.0
        for a, b in zip(cur, to):
            same = add(same, mul(a, b))
        side = X.where(X.lift(same) < 0.0, -1.0, 1.0)  # the two quaternions of one turn: the nearer
        return tuple(add(mul(mul(less(1.0, r), side), c), mul(r, t)) for c, t in zip(cur, to))

    def linear(self, p) -> np.ndarray:
        return _linear({"scale": self.scale(p, self.now["scale"]), "angle": self.angle(p, self.now["angle"]),
                        "skew": self.skew(p, self.now["skew"]) if self.leans else self.now["skew"],
                        "rotation": self.rotation(p, self.now["rotation"]) if self.turned else _UNTURNED})

    def middle_at(self, p, cur) -> list:
        start = [add(c, v) for c, v in zip(cur, _dot(_linear(self.now), self.middle))]
        end = [add(c, v) for c, v in zip(self.to["translation"], _dot(_linear(self.to), self.middle))]
        r = self.r_of(p)
        return [add(a, mul(r, less(b, a))) for a, b in zip(start, end)]

    def translation(self, p, cur):
        if not any(self.middle):
            return self._between(p, "translation", cur)
        return tuple(less(a, b) for a, b in zip(self.middle_at(p, cur), _dot(self.linear(p), self.middle)))


def _along(v, node, lead, target, r_of) -> list[Change]:
    """The changes of a member that came into the group since: it is turned, sized and moved with the first of those that
    go back, `lead`."""
    chain, captured = v._vs.builder, v._vs.captured
    way = _Way(lead, target, r_of, captured)
    if way.turned or way.leans or node.parent is not lead.parent:
        raise NotImplementedError(f"set(placement=...): {v._real!r} came into the group since the placement was taken, and "
                                  "goes along with the others only where they turn in the picture's plane and stand in one "
                                  "group: take it out, or put it back by itself")
    start = [add(c, m) for c, m in zip(way.now["translation"], _dot(_linear(way.now), way.middle))]

    def turn(p):
        return less(way.angle(p, way.now["angle"])[0], way.angle(0.0, way.now["angle"])[0])

    def size(p):
        return way.scale(p, way.now["scale"])[0] / way.now["scale"][0]

    def translation(p, cur):
        k, a = size(p), turn(p)
        x, y, z = (less(c, s) for c, s in zip(cur, start))
        c, s = X.cos(a), X.sin(a)
        away = [less(mul(c, x), mul(s, y)), add(mul(s, x), mul(c, y)), z]
        return tuple(add(m, mul(k, d)) for m, d in zip(way.middle_at(p, way.now["translation"]), away))

    return [Change(node, "translation", translation, chain=chain),
            Change(node, "angle", lambda p, cur: (add(cur[0], turn(p)),), chain=chain),
            Change(node, "scale", lambda p, cur: tuple(mul(c, size(p)) for c in cur), chain=chain)]


__all__ = ["Pose", "changes", "give", "record", "taken"]
