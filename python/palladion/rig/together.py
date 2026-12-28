"""One move of a thing and of what it goes along with: a tray and the cup attached to it in one group, a figure and what it carries.

What a move says of a thing is where that comes to be. A thing that goes along with another that the same move takes there would come twice as far, turned
twice. So it keeps of the move what the other's doesn't do to it: nothing of a shift or a turn, of a size its own about the place where it is held or
stands (`leave`). How it goes along is known where the move begins, and the script tells (`told`)."""

from __future__ import annotations

from dataclasses import replace
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core.properties import LINEAR
from palladion.mobject.form import Form
from palladion.mobject.frame import add, affine_vector, inverse, matmul3, mul, quaternion_matrix
from palladion.timeline.animation import TRANSFORM

from . import holding
from .reads import _script, now

_NUDGE = 1e-3


class Goes(NamedTuple):
    """How a thing goes along: with a node, where in the scene it is held or attached (`at`), how that is turned (`turn`, by columns; None for one that is kept
    upright), and the group of the hand in which what it goes with lies in turn, or None."""

    node: object
    at: tuple
    turn: np.ndarray | None
    on: int | None


def told(things, live: bool = False) -> dict:
    """By the groups of the hands, how each of some things goes, and what those go with, at this line of the script. `live`: the places as the film has them
    where an animation begins."""
    out, todo = {}, [of for h in things if hasattr(h, "get_family") for m in h.get_family() if (of := holding.held(m)) is not None]
    while todo:
        of = todo.pop()
        if id(of.node) in out or not of.hands:
            continue
        try:
            if not (n := of.who_now()):
                continue
            it, hand = of.hands[n - 1][0](), of.hands[n - 1][1]
            carrier = it if it in of.carriers else None
            if carrier is None and not _goes_with_body(it, hand):
                continue
            at, q = carrier._limb_now(hand) if carrier is not None else holding.pose(_limb(it, hand).tolist())
        except (ValueError, NotImplementedError):  # it goes by the time: the film alone knows where it is
            continue
        if live:
            at = X.replace_leaves(it._limb_at(hand, False)[0], lambda e: X.read(replace(e.owner, captured=True)) if e.op == X.Op.Read and not e.owner.captured else None)
        part = None if carrier is None else carrier.part()
        with_, node = (it, it.node) if carrier is None else (part[0], part[0].node) if part is not None else (carrier.to, carrier._one().node)
        on = holding.held(with_)
        out[id(of.node)] = Goes(node, tuple(at), None if carrier is not None and carrier.upright else quaternion_matrix((*q[1:], q[0])), None if on is None else id(on.node))
        if on is not None:
            todo.append(on)
    return out


def _limb(figure, hand: str) -> np.ndarray:
    return now([v for x in holding.limb_at(figure, hand) for v in x], "where a thing is held")


def _goes_with_body(figure, hand: str) -> bool:
    """Whether the hand goes along where the figure is moved: one that is on a place or a thing of the scene stays there."""
    figure = figure._itself
    node = (figure if (state := _script()) is None else state.touch(figure)).node
    was, there = node.base("translation"), _limb(figure, hand)[:3]
    try:
        node.translation = (was[0] + _NUDGE, *was[1:])
        return bool(np.linalg.norm(_limb(figure, hand)[:3] - there) > .5 * _NUDGE)
    finally:
        node.translation = was


def leave(item, changes: list, moves: dict) -> None:
    """Of the `changes` of `item`, those of what goes along with something that it moves too: what they are to do besides that."""
    from palladion.mobject.lowering import _chain, hand_of

    if (goes := vars(item).get("_goes_with")) is None:  # no script has followed the film so far: it has what is attached from its first frame on
        goes = told(getattr(item, "mobjects", ()), live=True) if _script() is None else {}
    if not goes:
        return
    for node, its in [*moves.values()]:
        hand = hand_of(node)
        if hand is None or id(hand) not in goes or any(id(n) in moves for n in _chain(node)):
            continue
        way, own = _motion(goes[id(hand)], moves, goes), _scene_map(node, its)
        if way is None or own is None:
            continue
        kept = next(c for c in its.values())
        new = Form(node, _left(own[0], way), plane=own[1] and way.plane, chain=kept.chain).changes()
        first = next(i for i, c in enumerate(changes) if c.node is node and c.prop in TRANSFORM)
        changes[first:] = [*new, *(c for c in changes[first:] if c.node is not node or c.prop not in TRANSFORM)]


def edited(things: list, L, about) -> dict:
    """Of an edit before the first play that takes `things` by the matrix `L` about a point, each by itself: by the ids of those that go along with another of
    them, what it is to do with them besides, a matrix and the point it is about."""
    goes = told(things)
    if not goes:
        return {}
    from palladion.mobject.lowering import hand_of

    whole = lambda p: (L, [add(x, mul(-1.0, y)) for x, y in zip(about, affine_vector(np.asarray(L), list(about), (0.0, 0.0, 0.0)))], 0.0)  # noqa: E731
    moves, out = {id(h.node): whole for h in things if h.node is not None}, {}
    for h in things:
        hand = None if h.node is None else hand_of(h.node)
        if hand is not None and id(hand) in goes and (way := _motion(goes[id(hand)], moves, goes)) is not None:
            out[id(h)] = _left(whole, way)(1.0)[0], way.at
    return out


class _Way(NamedTuple):
    """How a thing goes by what it goes with: that moves by `by`, `p -> (A, b, turn)`, in the scene, and it with the place `at`, turned as `turn` then is."""

    by: object
    plane: bool
    at: tuple
    turn: np.ndarray | None

    def rigid(self, p) -> tuple:
        """`(R, b, turn)`: the thing's own way."""
        A, b, turn = self.by(p)
        there = [add(x, y) for x, y in zip(affine_vector(np.asarray(A), list(self.at), (0.0, 0.0, 0.0)), b)]
        R, turn = (np.identity(3), 0.0) if self.turn is None else (_turn_of(A, self.turn), turn)
        return R, [add(x, mul(-1.0, y)) for x, y in zip(there, affine_vector(np.asarray(R), list(self.at), (0.0, 0.0, 0.0)))], turn


def _motion(goes: Goes, moves: dict, all_goes: dict) -> _Way | None:
    """How a thing that goes so goes by the move; None where that leaves alone what it goes with."""
    if callable(got := moves.get(id(goes.node))):
        return _Way(got, True, goes.at, goes.turn)
    if got is not None:
        got = _scene_map(*got)
        return None if got is None else _Way(got[0], got[1], goes.at, goes.turn)
    if goes.on in all_goes and (below := _motion(all_goes[goes.on], moves, all_goes)) is not None:
        return _Way(below.rigid, below.plane, goes.at, goes.turn)
    return None


def _scene_map(node, its: dict) -> tuple | None:
    """`(p -> (A, b, turn), whether that keeps the picture's plane)`: what a move does with a node, in the scene; None where its changes don't say."""
    if (form := next((c.form for c in its.values() if c.form is not None), None)) is not None:
        return form.at, form.plane
    if (at := next((c.scene for c in its.values() if c.scene is not None), None)) is not None:
        return at, True
    c = its.get("translation")
    if c is None or c.places or any(p in its for p in LINEAR):
        return None
    from palladion.mobject.lowering import _world_linear
    from palladion.mobject.membership import _is_root, in_hand

    held = in_hand(node)
    W = None if held is None and (node.parent is None or _is_root(node.parent)) else _world_linear(node.parent if held is None else held, True)

    def at(p):
        by = list(c.value(p, (0.0, 0.0, 0.0)))
        return np.identity(3), by if W is None else affine_vector(np.array(W, dtype=object).T, by, (0.0, 0.0, 0.0)), 0.0

    return at, True


def _left(own, way: _Way):
    """What is left of the map `own` once a thing has gone its `way`: `way^-1 own`."""
    alike = _alike(own, way.by)

    def at(p):
        A, b, turn = own(p)
        if alike and way.turn is not None and (k := _size(A)) is not None:  # a turn and an even size: that size, about where it is held
            left = np.identity(3) if isinstance(k, float) and k == 1.0 else np.array([[k if i == j else 0.0 for j in range(3)] for i in range(3)], dtype=object)
            turned = 0.0
        else:
            R, by, gone = way.rigid(p)
            left, turned = matmul3(inverse(R), np.asarray(A)), add(turn, mul(-1.0, gone))
            if not alike:
                step = affine_vector(np.asarray(inverse(R)), [add(x, mul(-1.0, y)) for x, y in zip(b, by)], (0.0, 0.0, 0.0))
                return left, step, turned
        return left, [add(x, mul(-1.0, y)) for x, y in zip(way.at, affine_vector(np.asarray(left), list(way.at), (0.0, 0.0, 0.0)))], turned

    return at


_TRIED = .21, .55, 1.0


def _numbers(values, some) -> np.ndarray:
    from palladion.timeline.mapped import _numbers as numbers

    return numbers([X.lift(v) for v in values], some.leaf)


def _alike(a, b) -> bool:
    """Whether two maps of the scene are one."""
    from palladion.timeline.mapped import _apart, _Some

    if a is b:
        return True
    for k, p in enumerate(_TRIED):
        some, ((A, s, _), (B, t, _)) = _Some(k), (a(p), b(p))
        if _apart(_numbers([*np.asarray(A).reshape(-1), *s], some), _numbers([*np.asarray(B).reshape(-1), *t], some)).any():
            return False
    return True


def _size(A):
    """The size of a map that turns and sizes evenly, None of any other."""
    from palladion.timeline.mapped import _Some

    A = np.asarray(A)
    M = np.asarray(_numbers(A.reshape(-1), _Some(5)), float).reshape(3, 3)
    k = float(np.linalg.norm(M[:, 0]))
    if np.linalg.det(M) <= 0 or not np.allclose(M.T @ M, k * k * np.identity(3), atol=1e-9 * max(1.0, k * k)):
        return None
    return 1.0 if abs(k - 1.0) < 1e-9 else X.sqrt(sum(v * v for v in A[:, 0])) if A.dtype == object else k


def _turn_of(A, turn: np.ndarray) -> np.ndarray:
    """How a thing on something that is turned by `turn` is turned further as the map `A` moves that: as its two first ways then lie (`attached.Carrier._stands`)."""
    x, y = (affine_vector(np.asarray(A), list(turn[:, i]), (0.0, 0.0, 0.0)) for i in (0, 1))
    if not any(isinstance(v, X.Expr) for v in (*x, *y)):
        x, y = np.asarray(x, float), np.asarray(y, float)
        x = x / np.linalg.norm(x)
        z = np.cross(x, y)
        z = z / np.linalg.norm(z)
        return np.stack([x, np.cross(z, x), z], axis=1) @ turn.T
    unit = lambda v: [c / X.sqrt(sum(d * d for d in v)) for c in v]  # noqa: E731
    x = unit(x)
    z = unit(holding._cross(x, y))
    return matmul3(np.array([x, holding._cross(z, x), z], dtype=object).T, turn.T)
