"""What takes the place of a part of an equation, of axes, of a layer, of any object that draws its parts in its own
coordinates, is in that object from there on, and stays where it is seen.

`ReplacementTransform(mouth, smile)` puts `smile` into the face as it begins: it goes with whatever is done to the face,
beside the change of shape itself too. A node has one parent for the whole film, so what comes is held by a `Seat`, a node
in the owner that takes back where the owner stood at that moment: under it the object keeps the coordinates of the scene
it was made in. The seat is made where something reaches the owner, or the owner follows something: else what comes stands
in the scene as any other object.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import Group, Node
from palladion.core.properties import PLACING, linear_part
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import matrix_quaternion
from palladion.mobject.membership import SEAT, _is_root, register_owner
from palladion.mobject.values import fold, is_expr

from .members import _family, _said, which


class SeatRefused(DiagnosticError, NotImplementedError):
    """What can't be in the object whose part it took the place of (MANIM_FORM_UNSUPPORTED)."""


@dataclass(eq=False, slots=True)
class Seat:
    owner: object  # what draws its parts in its own coordinates
    item: object  # the replacement that begins as the seat is taken
    node: Node
    of: object  # what took the place

    def above(self) -> list[Node]:
        """The owner's node, and those that hold it, the scene's root left out."""
        out, n = [], self.owner.node
        while n is not None and not _is_root(n):
            out.append(n)
            n = n.parent
        return out


class Seats:
    """The seats of one compile. `take` makes them, before anything is planned; `write` puts them in place, once every
    clip is written."""

    def __init__(self, compiler):
        self.compiler = compiler
        self.all: list[Seat] = []
        self.under: dict[int, Seat] = {}  # id of a node a seat holds -> the seat

    def take(self) -> None:
        lens = self.compiler.lens
        for moment in lens.members.moments:
            for change in moment.changes:
                for source, target in reversed(change.went):
                    if (owner := self._owner(source)) is not None:
                        self._take(owner, change.item, source, target)
        if self.all:
            lens.moved()

    def seat_of(self, h) -> Seat | None:
        """The seat that holds all that draws `h`."""
        its = [self.under.get(id(n)) for n in _tops(h)] if self.under else ()
        return its[0] if its and all(s is its[0] for s in its) else None

    def _owner(self, h):
        """What draws `h`, a part of it, in its own coordinates; None where nothing does, or a layout, whose items stand
        in slots."""
        holds = {id(p): p for n in _tops(h) for p in [n.parent]}
        if len(holds) != 1 or (p := next(iter(holds.values()))) is None:
            return None
        if (seat := getattr(p, SEAT, None)) is not None:
            return seat.owner
        owner = getattr(p, "_palladion_owner", None)
        return None if owner is None or getattr(owner, "LAYS_OUT", False) else owner

    def _take(self, owner, item, source, target) -> None:
        tops = [n for n in _tops(target) if n.parent is None or _is_root(n.parent)]  # a part of another stays that one's
        if not tops or not (by := self._reached(owner, item, target)):
            return
        self._refuse(owner, item, target, tops, by)
        last = _tops(source)[-1]
        while last.parent is not owner.node:
            last = last.parent
        node = Group(type_name="Seat")
        seat = Seat(owner, item, node, target)
        node.site = item.site
        setattr(node, SEAT, seat)
        register_owner(owner, node)
        owner.node.add(node)
        kids = owner.node.children
        kids.insert(next(k for k, n in enumerate(kids) if n is last) + 1, kids.pop())  # over what it takes the place of
        for n in tops:
            if n.parent is not None:
                n.parent.children[:] = [c for c in n.parent.children if c is not n]
                n.parent = None
            node.add(n)
            self.under[id(n)] = seat
        self.all.append(seat)

    def _reached(self, owner, item, target) -> list:
        """The animations that reach `owner`, or what holds it, once `item` has begun, without reaching `target` too by
        another name; `[None]` where it follows something."""
        from .animation import Animation
        from .lens import _operands

        lens, out = self.compiler.lens, []
        above = _above(owner.node)
        mine = {id(n) for n in _tops(target)}
        reach = {}  # what each reaches: whether the owner, whether the target beside it

        def its(play) -> tuple[bool, bool]:
            if id(play) not in reach:
                got = [h for x in _operands(play) for h in lens.family(play, x, but=above) if h.node is not None]
                reach[id(play)] = any(id(h.node) in above for h in got), any(id(h.node) in mine for h in got)
            return reach[id(play)]

        plays = [p for p in self.compiler.items if isinstance(p, Animation) and p is not item]
        for play in plays:
            if its(play)[0] and not its(play)[1] and not lens.over(play, item) and not any(
                    its(other)[1] and lens.begun(other, play) is None for other in plays if other is not play):
                out.append(play)
        if not out and any(is_expr(fold(c)) for n in above.values() for prop in PLACING for c in _components(n.base(prop))):
            out.append(None)
        return out

    def _refuse(self, owner, item, target, tops, by) -> None:
        from palladion.mobject.embed import InWorld

        c, lens, ids = self.compiler, self.compiler.lens, {id(n) for n in tops}

        def refuse(why: str):
            what = f"{_said(by[0])} reaches {which(owner)}" if by[0] is not None else f"{which(owner)} follows something"
            raise SeatRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"{what}, and {which(target)}, which {_said(item)} put in the place of a part of it, can't go with it: {why}. "
                "Put a copy of it there (`ReplacementTransform(part, y.copy())`), or act on the two together",
                *(by[0] or item).site[:2])

        if any(isinstance(getattr(n, "_palladion_owner", None), InWorld) for n in _above(owner.node).values()):
            refuse("the first lies on a plane in the world")
        if ids & c.present or any(play is not item and lens.begun(play, item) is not False and
                                  not lens._moves(play, "in", "start").isdisjoint(ids) for play in c.items):
            refuse("the film showed it before that, by itself")

    # -- where it stands ----------------------------------------------------------------------------------
    def write(self) -> None:
        """Puts each seat where it takes back what holds it, as that is when the seat is taken: in numbers where those are
        known, else read as the film plays."""
        for seat in self.all:
            path = [n for n in seat.above() if self._placed(n)]
            if not path:
                continue
            own = [self._held(seat, n) for n in path]
            if all(v is not None for v in own):
                M, t = np.identity(3), np.zeros(3)
                for v in own:  # the innermost first
                    L = np.array(linear_part(v["rotation"], v["angle"][0], v["skew"], v["scale"]))
                    M, t = L @ M, L @ t + np.array(v["translation"])
                self._state(seat, M, t)
            else:
                self._read(seat, path)

    @staticmethod
    def _placed(n: Node) -> bool:
        return any(n.clips(prop) or prop_stated(n, prop) for prop in PLACING)

    def _held(self, seat: Seat, n: Node) -> dict | None:
        """How `n` is placed as the seat is taken, in numbers; None where one of them isn't known."""
        out = {prop: self.compiler.held(n, prop, at=seat.item) for prop in PLACING}
        if out["scale"] is not None and 0.0 in out["scale"]:
            raise SeatRefused("MANIM_FORM_UNSUPPORTED",
                              f"{_said(seat.item)} puts {which(seat.of)} in the place of a part of {which(seat.owner)}, which "
                              "has no size then. Replace it once that is there, or the whole", *seat.item.site[:2])
        return None if None in out.values() else {prop: tuple(float(c) for c in v) for prop, v in out.items()}

    def _state(self, seat: Seat, M, t) -> None:
        Q, U = np.linalg.qr(np.linalg.inv(M))
        if np.linalg.det(Q) < 0:
            Q, U = -Q, -U
        turn = np.diag([1.0, 1.0, 1.0])  # as little turned as it can be: a size that isn't mirrored is above 0
        for i, j in ((0, 1), (0, 2), (1, 2)):
            if U[i, i] < 0 and U[j, j] < 0:
                turn[i, i], turn[j, j] = -turn[i, i], -turn[j, j]
                U[[i, j]] *= -1
        Q = Q @ turn
        size = np.diag(U)
        node = seat.node
        node.translation = tuple(float(c) for c in -np.linalg.inv(M) @ t)
        node.scale = tuple(float(c) for c in size)
        lean = [float(c) for c in (U[0, 1] / size[1], U[0, 2] / size[2], U[1, 2] / size[2])]
        if any(abs(c) > 1e-12 for c in lean):
            node.skew = tuple(lean)
        if abs(Q[2, 2] - 1.0) <= 1e-12:
            node.angle = math.atan2(Q[1, 0], Q[0, 0])
        else:
            node.rotation = matrix_quaternion(Q)

    def _read(self, seat: Seat, path: list[Node]) -> None:
        for n in path:
            q = [fold(c) for c in n.base("rotation")]
            if n.clips("rotation") or not all(isinstance(c, (int, float)) and abs(c) <= 1e-12 for c in q[:2]):
                raise SeatRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{_said(seat.item)} puts {which(seat.of)} in the place of a part of {which(seat.owner)}, which is turned "
                    "out of the plane of the picture by a value then. Turn it after that, or replace the whole",
                    *seat.item.site[:2])
        owner, node, iv = seat.owner.node, seat.node, self.compiler.lens.interval(seat.item)
        at = [[owner.read_world(4 * col + row, captured=True) for col in range(4)] for row in range(3)]
        (a, b, _, e), (c, d, _, f), (_, _, deep, z) = at
        det = X.where(X.eq(a * d - b * c, 0.0), 1.0, a * d - b * c)
        width = X.sqrt(c * c + d * d)
        angle = X.atan2(-c, d)
        values = {"translation": ((b * f - d * e) / det, (c * e - a * f) / det, -z / deep), "angle": (angle,),
                  "skew": (-(a * c + b * d) / det, 0.0, 0.0), "scale": (width / det, 1.0 / width, 1.0 / deep)}
        step = self.compiler.core.beat(0, label="seat", site=seat.item.site)
        self.compiler.core.constrain(iv.start, step.start, lo=0, hi=0, label="seat", site=seat.item.site)
        for prop, v in values.items():
            node.progress(prop, lambda p, *_, v=v: v, during=step, site=seat.item.site)


def prop_stated(n: Node, prop: str) -> bool:
    return getattr(type(n), prop).pid in n._props


def _components(v) -> tuple:
    return v if isinstance(v, (tuple, list)) else (v,)


def _tops(h) -> list[Node]:
    """What draws `h`: the nodes of its family that no other of them holds."""
    nodes = h.family_nodes()
    ids = {id(n) for n in nodes}
    return [n for n in nodes if not any(id(x) in ids for x in _above(n).values() if x is not n)]


def _above(n: Node) -> dict[int, Node]:
    out = {}
    while n is not None and not _is_root(n):
        out[id(n)] = n
        n = n.parent
    return out


__all__ = ["Seat", "SeatRefused", "Seats"]
