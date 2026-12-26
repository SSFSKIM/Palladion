"""What takes the place of a part of an equation, of axes, of a layer, of any object that draws its parts in its own
coordinates, is in that object from there on, and stays where it is seen. So is what a line gives that object after a play
(`face.add(hat)`).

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
from palladion.core import Group, Node, Tracker
from palladion.core.properties import PLACING, linear_part
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import is_live, matrix_quaternion
from palladion.mobject.membership import CARRIER, SEAT, _is_root, register_owner
from palladion.mobject.values import fold, is_expr

from .members import _family, _said, which


class SeatRefused(DiagnosticError, NotImplementedError):
    """What can't be in the object whose part it took the place of (MANIM_FORM_UNSUPPORTED)."""


@dataclass(eq=False, slots=True)
class Seat:
    owner: object  # what draws its parts in its own coordinates
    item: object  # what begins as the seat is taken
    nodes: list[Node]  # one for each node that draws what comes, so that each lies where it is told to among the parts
    of: object  # what comes
    before: Node = None  # the part under which it joins

    def path(self, compiler) -> list[Node]:
        """Those of them that stand, or are moved, anywhere but where the scene does."""
        return [n for n in self.above() if hasattr(n, CARRIER) or any(compiler.changed(n, p) or p in n.stated_properties() for p in PLACING)]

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
        self.over: dict[int, Node] = {}  # what a seat is in, at any depth, by its id

    def take(self) -> None:
        lens = self.compiler.lens
        for moment in lens.members.moments:
            for change in moment.changes:
                for source, target in reversed(change.went):
                    if (owner := self._owner(source)) is not None:
                        self._take(owner, change.item, source, target)
                for target in change.joins:
                    self._take(change.into, change.item, None, target, change.before)
        self.over = {id(n): n for seat in self.all for n in seat.above()}
        if self.all:
            lens.moved()

    def seat_of(self, h) -> Seat | None:
        """The seat that holds all that draws `h`."""
        its = [self.under.get(id(n)) for n in _tops(h)] if self.under else ()
        return its[0] if its and all(s is its[0] for s in its) else None

    def _owner(self, h):
        """What draws `h`, a part of it, in its own coordinates; None where nothing does, or a layout, whose items stand
        in slots."""
        its = [s.owner if (s := getattr(p, SEAT, None)) is not None else getattr(p, "_palladion_owner", None)
               for p in {id(n.parent): n.parent for n in _tops(h)}.values()]
        return its[0] if its and its[0] is not None and all(x is its[0] for x in its) and not getattr(its[0], "LAYS_OUT", False) else None

    def _take(self, owner, item, source, target, before=None) -> None:
        """`target` comes in the place of `source`, or (None) joins `owner` before its part `before` (None: last)."""
        tops = [n for n in _tops(target) if n.parent is None or _is_root(n.parent)]  # a part of another stays that one's
        if not tops or not (why := "it joins that" if source is None else self._reached(owner, item, target)):
            return
        self._refuse(owner, item, target, tops, why)
        last = _tops(source)[0] if source is not None else _tops(before)[0] if before is not None else None
        while last is not None and last.parent is not owner.node:
            last = last.parent
        seat, kids = Seat(owner, item, [], target, last if source is None else None), owner.node.children
        k = len(kids) if last is None else next(k for k, n in enumerate(kids) if n is last) + (source is not None)
        for n in tops:  # over what it takes the place of, under what it is before
            node = Group(type_name="Seat")
            node.site = item.site
            setattr(node, SEAT, seat)
            register_owner(owner, node)
            owner.node.add(node)
            kids.insert(k, kids.pop())
            k += 1
            seat.nodes.append(node)
            if n.parent is not None:
                n.parent.children[:] = [c for c in n.parent.children if c is not n]
                n.parent = None
            node.add(n)
            self.under[id(n)] = seat
        self.all.append(seat)

    def _reached(self, owner, item, target) -> str | None:
        """What reaches `owner`, or what holds it, once `item` has begun, without reaching `target` too by another name."""
        from .animation import Animation
        from .lens import _operands

        lens = self.compiler.lens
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
                return f"{_said(play)} reaches {which(owner)}"
        if any(n.isolate for n in above.values()):
            return f"{which(owner)} is drawn as one picture"
        if any(is_expr(fold(c)) for n in above.values() for prop in PLACING for c in _components(n.base(prop))):
            return f"{which(owner)} follows something"
        return None

    def _refuse(self, owner, item, target, tops, reached: str) -> None:
        from palladion.mobject.embed import InWorld

        c, lens, ids = self.compiler, self.compiler.lens, {id(n) for n in tops}

        def refuse(why: str):
            joins = "_grows" in vars(item)
            said = f"{which(owner)} can't take {which(target)} in" if joins else (
                f"{reached}, and {which(target)}, which {_said(item)} put in the place of a part of it, can't go with it")
            raise SeatRefused("MANIM_FORM_UNSUPPORTED", f"{said}: {why}. " + (
                "Give it a copy (`x.add(y.copy())`), or act on the two together" if joins else
                "Put a copy of it there (`ReplacementTransform(part, y.copy())`), or act on the two together"), *item.site[:2])

        if any(isinstance(getattr(n, "_palladion_owner", None), InWorld) for n in _above(owner.node).values()):
            refuse("the first lies on a plane in the world")
        if ids & c.present or any(play is not item and lens.begun(play, item) is not False and
                                  not lens.row(play, "in", "start").isdisjoint(ids) for play in c.items):
            refuse("the film showed it before that, by itself")

    # -- where it stands ----------------------------------------------------------------------------------
    def write(self) -> None:
        """Puts each seat where it takes back what holds it, as that is when the seat is taken: in numbers where those are
        known, else read as the film plays. What another change does to it at that very moment comes after."""
        for seat in self.all:
            if not (path := seat.path(self.compiler)):
                continue
            self._refuse_follower(seat, path)
            own = [_known(self.compiler, n, seat.item) for n in path]
            if any(v["scale"] is not None and 0.0 in v["scale"] for v in own):
                raise SeatRefused("MANIM_FORM_UNSUPPORTED",
                                  f"{_said(seat.item)} puts {which(seat.of)} into {which(seat.owner)}, which has no size then: do "
                                  "that once it has one", *seat.item.site[:2])
            if all(None not in v.values() for v in own):
                M, t = np.identity(3), np.zeros(3)
                for v in own:  # the innermost first
                    L = np.array(linear_part(v["rotation"], v["angle"][0], v["skew"], v["scale"]), float)
                    M, t = L @ M, L @ t + np.array(v["translation"], float)
                self._state(seat, M, t)
            elif any(_jumps(self.compiler, n, seat.item) for n in path):  # a read would find what comes after, too
                self._state(seat, *self._by_script(seat))
            else:
                self._read(seat, path)

    def _refuse_follower(self, seat: Seat, path: list[Node]) -> None:
        """What follows something itself says where it is in the scene, and in something that is moved later it would be moved
        by that besides."""
        c = self.compiler
        said = c.bindings.of
        follows = next((n for node in seat.nodes for n in node.children for prop in PLACING if is_live(*_components(n.base(prop))) or any(
            live for _, live in said.get((id(n), prop), (n, ()))[1])), None)
        if follows is not None and any(hasattr(n, CARRIER) or is_live(*_components(n.base(prop))) or any(
                not c.lens.over(leaf, seat.item) for leaf, *_ in c.written.get((id(n), prop), ())) for n in path for prop in PLACING):
            raise SeatRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(seat.item)} puts {which(seat.of)} into {which(seat.owner)}, and it follows something itself while the whole "
                "is moved, turned or sized: it would go by both. Have only one of the two follow, or replace a part by something that "
                "stands by itself in the whole", *seat.item.site[:2])

    @staticmethod
    def _by_script(seat: Seat) -> tuple:
        """How the owner is placed as the seat is taken, as the script had it at that line (`ScriptState._frame`)."""
        got = vars(seat.item).get("_over", {}).get(id(seat.owner))
        if got is None:
            raise SeatRefused("MANIM_FORM_UNSUPPORTED",
                              f"{_said(seat.item)} puts {which(seat.of)} into {which(seat.owner)}, which something else moves, "
                              "turns or sizes at that very moment, and only the build knows where it was before. Let a frame "
                              "pass between the two (`scene.wait(1 / 30)`)", *seat.item.site[:2])
        M, t = np.identity(3), np.zeros(3)
        M[:2, :2], t[:2] = got
        return M, t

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
        lean = [float(c) for c in (U[0, 1] / size[1], U[0, 2] / size[2], U[1, 2] / size[2])]
        for node in seat.nodes:
            node.translation = tuple(float(c) for c in -np.linalg.inv(M) @ t)
            node.scale = tuple(float(c) for c in size)
            if any(abs(c) > 1e-12 for c in lean):
                node.skew = tuple(lean)
            if abs(Q[2, 2] - 1.0) <= 1e-12:
                node.angle = math.atan2(Q[1, 0], Q[0, 0])
            else:
                node.rotation = matrix_quaternion(Q)

    def _read(self, seat: Seat, path: list[Node]) -> None:
        for n in path:
            q = [fold(c) for c in n.base("rotation")]
            if self.compiler.changed(n, "rotation") or not all(isinstance(c, (int, float)) and abs(c) <= 1e-12 for c in q[:2]):
                raise SeatRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{_said(seat.item)} puts {which(seat.of)} into {which(seat.owner)}, which is turned out of the plane of "
                    "the picture by a value then. Turn it after that, or replace the whole",
                    *seat.item.site[:2])
        owner, iv = seat.owner.node, self.compiler.lens.interval(seat.item)
        at = [[owner.read_world(4 * col + row, captured=True) for col in range(4)] for row in range(3)]
        (a, b, _, e), (c, d, _, f), (_, _, deep, z) = at
        det = X.where(X.eq(a * d - b * c, 0.0), 1.0, a * d - b * c)
        width = X.sqrt(c * c + d * d)
        angle = X.atan2(-c, d)
        values = {"translation": ((b * f - d * e) / det, (c * e - a * f) / det, -z / deep), "angle": (angle,),
                  "skew": (-(a * c + b * d) / det, 0.0, 0.0), "scale": (width / det, 1.0 / width, 1.0 / deep)}
        step = self.compiler.core.beat(0, label="seat", site=seat.item.site)
        self.compiler.core.constrain(iv.start, step.start, lo=0, hi=0, label="seat", site=seat.item.site)
        for node, (prop, v) in ((n, x) for n in seat.nodes for x in values.items()):
            node.progress(prop, lambda p, *_, v=v: v, during=step, site=seat.item.site)


def _known(compiler, n: Node, item) -> dict:
    """How `n` is placed as `item` begins, by property: in numbers, None where they aren't known."""
    lens = compiler.lens
    if (time := getattr(n, CARRIER, None)) is not None and (time.since is None or lens.begun(time.since, item) is not False):
        return dict.fromkeys(PLACING)
    return {prop: compiler.held(n, prop, at=item, later=lambda leaf: lens.begun(leaf, item) is None) for prop in PLACING}


def _jumps(compiler, n: Node, item) -> bool:
    """Whether something places `n` anew at the moment that `item` begins, and after that."""
    if (time := getattr(n, CARRIER, None)) is not None:
        return any(_jumps(compiler, x, item) for x in _above(time.by.node).values())
    lens = compiler.lens
    mine = lens.interval(item)
    for leaf in {id(leaf): leaf for prop in PLACING for leaf, *_ in compiler.written.get((id(n), prop), ())}.values():
        its = lens.interval(leaf)
        if its.max == 0 and leaf is not item and not lens.begun(leaf, item):
            got = compiler._solved_pair(its, mine) if compiler._frames(need=False) is not None else None
            if got is None or got[0][0] == got[1][0]:
                return True
    return False


def drawn_now(h, members, when) -> list[tuple]:
    """What the box of `h` is of at the moment `when`: `(a node, its object or None, whether it is of what the node draws
    itself and not of what is under it)`. One of all that `h` draws where nothing took the place of a part, joined or left."""
    from .presence import _subtree

    if h.node is None:
        return list({(id(b[0]), b[2]): b for m in members.members(h, when) for b in drawn_now(m, members, when)}.values())
    if getattr(h, "LAYS_OUT", False) or not members.touches(h):
        return [(h.node, h, False)]
    family, stands = _family(h), _family(h, lambda x: members.members(x, when))
    away = {id(n) for k, m in family.items() if k not in stands and m.node is not None for n in _subtree(m.node)}
    away |= {id(n) for x in _subtree(h.node) if getattr(x, SEAT, None) is not None for n in _subtree(x)}
    if not away and family.keys() == stands.keys():
        return [(h.node, h, False)]
    out, stack = [], [h.node]
    while stack:
        n = stack.pop()
        if id(n) not in away:
            if not (partly := any(id(x) in away for x in _subtree(n))) or not isinstance(n, (Group, Tracker)):
                out.append((n, None, partly))
            stack += n.children if partly else ()
    its = {}
    for k, m in stands.items():
        if k not in family and not any(k != o and k in _family(x) for o, x in stands.items() if o not in family):
            its |= {(id(b[0]), b[2]): b for b in drawn_now(m, members, when)}
    return [*out, *its.values()]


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


__all__ = ["Seat", "SeatRefused", "Seats", "drawn_now"]
