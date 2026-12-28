"""What goes along with another thing and isn't its member: a cup on a tray, a hat on a head, a bird on a branch (`Mobject.attach_to`, `detach`).

**What it is attached to has it as a hand would** (`holding`): it takes it at a line of the script, the thing goes and turns with it from there as it then lay, and
whoever takes the thing later, a hand or something else, has it from that. So where a thing is has one account, whoever carries it, and who follows whom is
decided there once: the film finds how the thing lay as it was taken, the script reads where it is, and it may be moved, turned and copied meanwhile like any
other. A hand that puts it down where it stood before puts it back (`Carrier.takes_back`): from then on it goes along again.

`upright`: the thing keeps its own turn, and what of it touches the other stays at its place there."""

from __future__ import annotations

import weakref

import numpy as np

from palladion import expr as X
from palladion.mobject.frame import matrix_quaternion
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker

from . import holding
from .reads import _begins, beginning, now, once

NAME = holding.NAME
_PARTS = 64  # of what has more it is the whole that something stands on
_SAME = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0)


class Carrier:
    """Something that carries a thing. It has what `holding.Held` asks of a figure whose hand has it: `_limb_at`, where the place is that the thing is attached at, and
    how that is turned. `on`: that place, in its own coordinates, is told by its numbers `GRIP`."""

    def __init__(self, held: holding.Held, to, upright: bool, by=None):
        self.held, self.to, self.upright, self.by = weakref.ref(held), to, upright, by  # `by`: the figure's hand that put it back, whose acts say so
        self.far = 0.0  # how far the thing's middle was from it as it was attached
        self.shape = None if self.part() is not None else self._shape()  # what is turned as it is, as its own points lay as it was attached to
        #: How its own coordinates have changed since: three ways and a place, twelve numbers, which the film has as it begins (`settles`).
        self.went = [ValueTracker(v) for v in _SAME] if self.shape is not None else []
        for i, t in enumerate(self.went):
            t.node._says_now = lambda i=i: (self._went_now()[i], 0.0)
        self.foreseen: tuple | None = None  # while an act asks for a later second of its own: where the part of its figure is then

    @property
    def _itself(self) -> "Carrier":
        return self

    def _puts(self, hand: str) -> bool:
        """It is no hand (`holding.Hands._puts`)."""
        return False

    def _at_hand(self, hand: str) -> None:
        """What tells where it is has to be there when the timeline is compiled."""
        if (got := self.part()) is not None and not hasattr(got[0], "_keeps"):  # a drawn figure has all its places
            got[0]._at_hand(got[1])

    # -- what it is ------------------------------------------------------------------------
    def part(self) -> tuple | None:
        """The figure whose part it is, and that's name; None for anything else."""
        figure = getattr(self.to, "rig", None) or getattr(self.to, "figure", None)
        return None if figure is None else (figure._itself, self.to.name)

    def _one(self):
        """What is turned as it is: of a group a member."""
        return next((m for m in self.to.get_family() if m.node is not None and not getattr(m, "submobjects", ())), self.to)

    def _shape(self) -> np.ndarray | None:
        """The points of what is turned as it is, in the coordinates of its node, at this line of the script or in the film; None where nobody knows them."""
        from palladion.figures.stage import _own_so

        one = self._one()
        if one.node is None or (p := holding._own_points(one)) is None or not len(p):
            return None
        A, b = _own_so(one)
        return np.linalg.solve(A, (p[:: max(len(p) // 64, 1)] - b).T).T

    def _went_now(self) -> tuple:
        """How its own coordinates have changed since then: an edit before the first play moves a drawing's points and not its node, and a drawing that a play tilts
        has its points laid flat before the film begins."""
        return once((id(self), "went"), self._goes_so)

    def _goes_so(self) -> tuple:
        was, now_ = self.shape, self._shape()
        if now_ is None or len(now_) != len(was) or np.allclose(now_, was, atol=1e-9):
            return _SAME
        b, *ends = (holding._gone_along(was, now_, p) for p in np.vstack([np.zeros(3), np.eye(3)]))
        return tuple(float(v) for p in (*(e - b for e in ends), b) for v in p)

    def settles(self) -> None:
        """The film is compiled: it has these numbers as it begins."""
        if self.went:
            token = _begins.set(True)
            try:
                with beginning():
                    got = self._goes_so()
            finally:
                _begins.reset(token)
            for t, v in zip(self.went, got):
                t.node.value = (round(v, 12), 0.0)

    def _in(self):
        """What is known of it as a thing in hands itself, if it is one: a tray that somebody carries."""
        of = holding.held(self.to)
        return of if of is not None and of.hands else None

    def figures(self) -> set:
        """The figures by which it goes: whose part it is, and in whose hands it lies at some time."""
        if (got := self.part()) is not None:
            return {got[0]}
        return holding.figures_by(of) if (of := self._in()) is not None else set()

    def nodes(self) -> list:
        """The nodes that say where it is."""
        return [self.part()[0].node] if self.part() is not None else [h.node for h in self.to.get_family() if h.node is not None]

    # -- where it is -----------------------------------------------------------------------
    def _limb_at(self, hand: str, still=False) -> tuple:
        """The place that the thing is attached at, and how that is turned, at every moment."""
        p, q, sizes = self._stands(still)
        on = [self.held()._value(self.held().number(self, hand), holding.GRIP, i) for i in range(3)]
        return self._place(p, q, sizes, on)

    def _limb_now(self, hand: str, still=False, on=None) -> tuple:
        """And at this line of the script. `on`: another place of it."""
        p, q, sizes = self.stands_now(still)
        if on is None:
            on = now([self.held()._value(self.held().number(self, hand), holding.GRIP, i) for i in range(3)], "where a thing is attached")
        return self._place(p, q, sizes, tuple(map(float, on)))

    def _place(self, p, q, sizes, on) -> tuple:
        return tuple(a + b for a, b in zip(p, holding.turned(q, tuple(k * v for k, v in zip(sizes, on))))), (1.0, 0.0, 0.0, 0.0) if self.upright else q

    def _stands(self, still=False) -> tuple:
        """Where its own coordinates have their origin in the scene, how they are turned, and how large each of their ways is, at every moment."""
        if (got := self.part()) is not None:
            figure, name = got
            size = X.sqrt(sum(figure.node.read_world(i) ** 2 for i in range(3)))
            return *figure._limb_at(name, still), (size, size, size)
        from palladion.mobject.frame import _quaternion_of

        node, of = self._one().node, self._in()
        world = [node.read_world(i) for i in range(16)] if of is None else [node.read_world(i, frame=of.node) for i in range(16)]
        ways, at = [world[4 * k:4 * k + 3] for k in range(3)], world[12:15]
        if self.went:
            went = [t.node.read("value", 0) for t in self.went]
            *x, b = ([sum(c * w[i] for c, w in zip(went[3 * k:3 * k + 3], ways)) for i in range(3)] for k in range(4))
            at, ways = [p + d for p, d in zip(at, b)], x
        sizes = [X.sqrt(X.maximum(sum(v * v for v in w), 1e-24)) for w in ways]
        x, y, z = ([v / n for v in w] for w, n in zip(ways, sizes))
        over = X.where(sum(a * b for a, b in zip(holding._cross(x, y), z)) < 0, -1.0, 1.0)  # what is mirrored shows its other side, as a hand of one does
        R = np.array([x, y, [over * v for v in z]], dtype=object).T
        i, j, k, w = _quaternion_of(R)
        got = tuple(at), (w, i, j, k)
        return *(got if of is None else holding.on(of.lies(still), got)), (sizes[0], sizes[1], over * sizes[2])

    def stands_now(self, still=False) -> tuple:
        """The same in numbers, at this line of the script."""
        from palladion.figures.stage import _lies_so

        if (got := self.part()) is not None:
            (figure, name), so = got, self.foreseen
            if so is None:
                p, q = holding.limb_at(figure, name, still)
                so = holding.pose(now([*p, *q], "where a thing is attached").tolist())
            return *so, 3 * (float(np.linalg.norm(_lies_so(figure)[0][:, 0])),)
        of = self._in()
        if of is None:
            A, b = _lies_so(self._one())
        else:
            with of.by_itself():
                A, b = _lies_so(self._one())
        if self.went:
            went = np.reshape(self._went_now(), (4, 3)).T
            A, b = A @ went[:, :3], A @ went[:, 3] + b
        sizes = np.maximum(np.linalg.norm(A, axis=0), 1e-12)
        R = A / sizes
        over = -1.0 if np.linalg.det(R) < 0 else 1.0
        *v, w = matrix_quaternion(R * (1.0, 1.0, over))
        got = tuple(map(float, b)), (float(w), *map(float, v))
        return *(got if of is None else holding.on(of.now(still), got)), (float(sizes[0]), float(sizes[1]), over * float(sizes[2]))

    # -- taking ----------------------------------------------------------------------------
    def takes(self, there: tuple, box) -> tuple:
        """What it is to say of a thing that lies `there` in its place, its own `box`: the place it is attached at, in the carrier's coordinates, and how it lies to that."""
        p, q, sizes = self.stands_now()
        middle = np.array(holding.moved(there, tuple(box.mean(0))))
        at = np.array(holding.moved(there, tuple(self._touches(there, box, middle))))
        off = holding.turned((q[0], -q[1], -q[2], -q[3]), tuple(map(float, at - p)))
        on = tuple(a / k for a, k in zip(off, sizes))
        self.far = self._away(middle)
        return on, holding.on(holding.back(self._limb_now(NAME, on=on)), there)

    def _touches(self, there: tuple, box, middle) -> np.ndarray:
        """What of the thing is nearest to it, a cup's foot on a tray, in the thing's own place."""
        near = self._nearest(middle)
        return np.clip(holding.moved(holding.back(there), tuple(map(float, near))), box[0], box[1])

    def _nearest(self, p) -> np.ndarray:
        if self.part() is not None:
            return np.array(self.stands_now()[0])
        parts = [m for m in self.to.get_family() if m.node is not None and not getattr(m, "submobjects", ())]
        if not 1 < len(parts) <= _PARTS:
            parts = [self.to]
        # Of a tray with a rim the plate is what a cup stands on, though all of the tray goes higher.
        near = [np.clip(p, np.minimum(c[:3], c[3:]), np.maximum(c[:3], c[3:])) for c in map(holding._corners, parts)]
        return min(near, key=lambda q: float(np.linalg.norm(q - p)))

    def _away(self, p) -> float:
        return float(np.linalg.norm(np.asarray(p) - self._nearest(p)))

    def takes_back(self, there: tuple, middle) -> bool:
        """Whether a thing that is put down `there`, its own `middle`, is put back on it: no farther off than it was as it was attached, but for its own size."""
        return self._away(np.array(holding.moved(there, tuple(map(float, middle))))) <= self.far + self.held().size + 1e-9


def by_hands(thing, to=None) -> bool:
    """Whether what goes along with what is told here: of a part of a figure and of what hands ever have, or of what that is on. All else the film's own nodes carry
    (`animation.attach`), and a hand that then comes for one of the two has it told here from there on (`takes_over`)."""
    return any(x is not None and holding.held(x.__dict__.get("_real", x)) is not None for x in (thing, to) if isinstance(x, Mobject)) or getattr(to, "rig", None) is not None or getattr(to, "figure", None) is not None


def _carried(thing) -> list:
    """What goes along with something by the film's own nodes that is `thing` or goes along with that, `[(what, whether that is all of the thing, with what)]`: what a line named, a group too,
    unless hands take a part of it alone."""
    from palladion.animation.attach import FIRST, NAMED, tops
    from palladion.mobject.at_line import script

    its, state, out = {id(h) for h in thing.get_family()}, script(), {}
    goes = [(x, to) for x, (_, to, *_) in FIRST.items() if state is None or x not in state.along.begun] + [(x, h.to) for h in (() if state is None else state.along.all) for x in h.what]
    along = {id(x) for x, _ in goes}
    for x, to in goes:
        what, with_ = (ref() for ref in NAMED.get(x, (lambda: None, lambda: None)))
        parts = [] if what is None or with_ is None else list(tops(what))
        if parts and all(id(m) in along and [id(ref()) for ref in NAMED.get(m, ())] == [id(what), id(with_)] for m in parts) and (id(what) in its or not any(id(m) in its for m in parts)):
            x, to = what, with_
        if (mine := id(x) in its) or any(id(h) in its for h in to.get_family()):
            out.setdefault(id(thing) if mine else id(x), (x, mine, to))
    return [*out.values()]


def comes_for(thing) -> None:
    """A pose has a hand take a thing: what goes along with it, or it with another, is told here from this line on, before any play."""
    thing = thing.__dict__.get("_real", thing)
    if hasattr(thing, "get_family") and _carried(thing):
        holding.holding(thing)


def takes_over(of) -> None:
    """The same as such a thing is first known to hands (`holding.holding`)."""
    from palladion.animation.attach import FIRST, tops
    from palladion.mobject.at_line import script

    begun = () if (state := script()) is None else state.along.begun
    for x, mine, to in _carried(of.thing()):
        x = of.thing() if mine else x
        for one in tops(x):
            if one in FIRST and one not in begun:
                del FIRST[one]
            else:
                one._attached(None)
        attach(x, to)


def attach(thing, to, upright: bool = False):
    """`thing.attach_to(to)`."""
    thing, to = _plain(thing, "attach_to"), _plain(to, "attach_to", "what it is attached to")
    family = {id(h) for h in thing.get_family()}
    if any(id(h) in family for h in to.get_family()):
        raise ValueError(f"attach_to: {to!r} is {thing!r} itself or a part of it, which goes along with it anyway")
    of = holding.holding(thing)
    if of.thing() is not thing:
        raise NotImplementedError(f"attach_to: {thing!r} is in {of.thing()!r}, which a hand takes or that is attached as a whole somewhere in the script: attach that")
    carrier = of.carrier(to, bool(upright))
    if (goes := holding.held(to)) is not None and (goes is of or of in holding.rides_on(goes)):
        raise ValueError(f"attach_to: {to!r} goes along with {thing!r} already, and neither would be anywhere if each went by the other: detach one first")
    n, there = of.number(carrier, NAME), of.now()
    box = own_box(of)
    on, lies = carrier.takes(there, box)
    number = 1.0 + max((v for k in range(1, len(of.hands) + 1) for v in (of.number_now(k, holding.TOOK), of.number_now(k, holding.LEFT))), default=0.0)
    of.unsure = of.unsure or not (sure := of.stands_still())
    say = {holding.IN: (*lies[0], *lies[1]), holding.AT: (*there[0], *there[1]), holding.GRIP: on, holding.MID: (*of.middle(), float(sure))}
    if of.rides:
        say[holding.RIDE] = (0.0, *(v for p in of.places_now() for v in p))
    of.takings.setdefault(carrier, {}).setdefault(n, []).append(number)
    _says(of, n, say | {holding.TOOK: (number,)})
    return thing


def detach(thing):
    """`thing.detach()`."""
    thing = _plain(thing, "detach")
    of = holding.held(thing)
    n = 0 if of is None or not of.hands else of.who_now()
    if not n:
        raise ValueError(f"detach: {thing!r} is attached to nothing at this line")
    if not isinstance(carrier := of.hands[n - 1][0](), Carrier):
        raise ValueError(f"detach: {thing!r} is in {of.hands[n - 1][1]!r} of {carrier!r} at this line: a pose of {{'holds': None}} lets go of it")
    there = of.now()
    _says(of, n, {holding.AT: (*there[0], *there[1]), holding.LEFT: (of.number_now(n, holding.TOOK),), holding.TOOK: (0.0,)})
    return thing


def _plain(thing, word: str, what: str = "what is attached"):
    if is_view(thing):
        raise TypeError(f"x.{word}(...) holds from its line on and takes no time: it is no part of an animation. Write it as a line of its own")
    if not isinstance(thing, Mobject) or getattr(thing, "_VALUE", False):
        raise TypeError(f"{word}: {what} is a thing of the scene or a part of a figure, not {type(thing).__name__}")
    return thing.__dict__.get("_real", thing)


def own_box(of) -> np.ndarray:
    """The least and the greatest corner of a thing in its own place, whatever has it."""
    with of.by_itself():
        a = holding._corners(of.thing()).reshape(2, 3)
    return np.stack([a.min(0), a.max(0)])


def _says(of, n: int, values: dict) -> None:
    """Sets what is known of a thing in the hands of one that has it, at this line of the script: where the film has the thing, from here on."""
    from palladion.mobject import at_line
    from palladion.timeline.animation import Parallel

    from .reads import current_value

    row = [(of.values[n, which, i], float(v)) for which, vs in values.items() for i, v in enumerate(vs)]
    row = [(t, v) for t, v in row if isinstance(was := current_value(t), X.Expr) or abs(float(was) - v) > 1e-12]
    if not at_line.plays(of.thing(), lambda: Parallel(*(t.animate(run_time=0).set_value(v) for t, v in row))):
        for t, v in row:
            t.set_value(v)


def copied(thing, memo: dict) -> None:
    """After a copy of `thing`, `memo` telling what was copied as what: the copy goes along with what the thing went with, or with the copy of that."""
    of = thing.__dict__.get("_lent")
    if of is None or of.thing() is not thing or not of.hands or not (n := of.who_now()):
        return
    if isinstance(c := of.hands[n - 1][0](), Carrier):
        attach(memo[id(thing)], memo.get(id(c.to), c.to), c.upright)
