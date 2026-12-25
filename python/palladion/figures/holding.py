"""Things that hands take, carry and put down: `{"right hand": {"at": cup, "holds": cup}}`, and later `{"right hand": {"holds": None}}`.

What is held keeps its own place, turn and size, as the author gave it and goes on animating it, and lies in a group put round it when the
timeline is compiled (`place`), as `mobject/world.py` puts one round what stands at a distance. That group's transform is `Held.lies`: while a
hand has the thing, the hand's, times how the thing lay in it when it was taken; else where it was last put, which is nowhere else before the
first hand. So who reads where the thing is reads the truth, before, meanwhile and after.

What it follows from are values (`Held.values`): which hand has it, how it lies in that, and where it lies by itself. An act sets them at the
moment that a hand arrives (`stage.Figure._takes`), from what the plain form says of the hand then, as far as a script can know it: that goes on
from there. What the film shows is taken at that frame from where hand and thing then are (`Held._kept`), whatever else moved them on the way: so
nothing jumps as a hand takes it or lets go.

A hand that was sent to a thing and then has it would follow itself. So the hand goes on being where the thing lay by itself, or in the hands that had it
before (`Held.aside`), and a look at it goes by the hand as it is but for looks."""

from __future__ import annotations

import weakref

import numpy as np

from palladion import expr as X
from palladion.core import Group, Tracker
from palladion.core.nodes import ReadTarget
from palladion.expr import read
from palladion.mobject import membership
from palladion.mobject.tracker import ValueTracker
from palladion.rig.reads import now, write
from palladion.timeline.stepped import Stepped

_FIGURES: weakref.WeakSet = weakref.WeakSet()
_ANY = [False]  # whether a hand of this process has ever held anything: who holds nothing pays nothing
#: What an act moves of a thing that is held: which hand has it, how it lies there, where it lies by itself, and how the hand that took it is on it.
WHO, IN, AT, GRIP = "who", "in", "at", "grip"
REST = {WHO: (0.0,), IN: (0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0), AT: (0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0), GRIP: (0.0,) * 12}


# A place and a turn, (x, y, z) and a quaternion with w first, of numbers or of expressions.
def _cross(a, b):
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def turned(q, v):
    w, u = q[0], q[1:]
    c = [a + w * b for a, b in zip(_cross(u, v), v)]
    return tuple(a + 2 * b for a, b in zip(v, _cross(u, c)))


def on(a, b):
    """The one after the other: `b`, as `a` has it."""
    (p, q), (o, r) = a, b
    turn = (q[0] * r[0] - q[1] * r[1] - q[2] * r[2] - q[3] * r[3], *(q[0] * y + r[0] * x + z for x, y, z in zip(q[1:], r[1:], _cross(q[1:], r[1:]))))
    return tuple(x + y for x, y in zip(p, turned(q, o))), turn


def back(a):
    p, q = a
    q = q[0], -q[1], -q[2], -q[3]
    return tuple(-x for x in turned(q, p)), q


def moved(a, v):
    return tuple(x + y for x, y in zip(a[0], turned(a[1], v)))


class Held:
    """What is known of a thing that a hand holds at some time of the film."""

    def __init__(self, thing):
        self.thing = weakref.ref(thing)
        self.node = Group(type_name="Held")
        self.hands: list = []  # (the figure, its hand), by their numbers from 1
        self.bare = False  # while its own place is asked, whatever hand has it
        self.values = {(k, i): ValueTracker(v) for k, vs in REST.items() for i, v in enumerate(vs)}
        self.kept = {(k, i): ValueTracker(0.0) for k, vs in REST.items() if k != GRIP for i in range(len(vs))}
        stepped = Stepped(self._kept, hold=True)
        for of, t in self.kept.items():
            write(t.node, "value", (self._value(*of), 0.0))
            t.node._stepped = stepped

    def _kept(self, dt: float) -> list:
        """The steps of one updater. In the frame after another hand has it, or none, how it lies there is worked out from where hand and thing were as
        that hand arrived, and from then on it goes along: what these read of each other is as the frame before left it (`Node.step`)."""
        told, last = self._value(WHO, 0), Tracker()
        last.value = (told, 0.0)
        who, was = last.read("value", 0), self.kept[WHO, 0].node.read("value", 0)
        before, changed = self._along(enumerate(self.hands, 1), False), abs(who - was) > .5
        lies = self._pose(IN)
        for i, (f, hand) in enumerate(self.hands, 1):
            lies = tuple(tuple(X.where(X.eq(who, float(i)), a, b) for a, b in zip(x, y)) for x, y in zip(on(back(f()._limb_at(hand, False)), before), lies))
        out = [(last, lambda s: (told, 0.0)), (self.kept[WHO, 0].node, lambda s: (who, 0.0))]
        for which, when, new in ((IN, who > .5, lies), (AT, who < .5, before)):
            for i, v in enumerate((*new[0], *new[1])):
                out.append((self.kept[which, i].node, lambda s, when=when, v=v: (X.where(changed & when, v, s.value[0]), 0.0)))
        return out

    def number(self, figure, hand: str) -> int:
        for i, (f, h) in enumerate(self.hands, 1):
            if f() is figure and h == hand:
                return i
        self.hands.append((weakref.ref(figure), hand))
        for still in (False, "looks", True):  # at hand when the timeline is compiled
            figure._part(hand, still)
        for f in _FIGURES:  # who looks at it or reaches for it goes by this hand too from now on
            f._unsettled = True
        return len(self.hands)

    def _value(self, *of):
        return self.values[of].node.read("value", 0)

    def _pose(self, which: str) -> tuple:
        v = [self.kept[which, i].node.read("value", 0) for i in range(7)]
        return tuple(v[:3]), tuple(v[3:])

    def _along(self, among, still) -> tuple:
        who, lies = self.kept[WHO, 0].node.read("value", 0), self._pose(AT)
        for i, (f, hand) in among:
            has, there = X.eq(who, float(i)), on(f()._limb_at(hand, still), self._pose(IN))
            lies = tuple(tuple(X.where(has, a, b) for a, b in zip(x, y)) for x, y in zip(there, lies))
        return lies

    def lies(self, still=False) -> tuple:
        """How it is moved from its own place at every moment. `still`: by which twin of the hand (`stage.Figure._part`)."""
        return self._along(enumerate(self.hands, 1), still)

    def aside(self, figure, hand: str) -> tuple:
        """The same for a hand of `figure` that is put on it: of the hands that had it before this one did; what this one has done with it is apart."""
        first = next((i for i, (f, h) in enumerate(self.hands) if f() is figure and h == hand), len(self.hands))
        return self._along(enumerate(self.hands[:first], 1), True)

    def seen(self, how: tuple) -> tuple:
        """Where its middle is, being moved so: an expression."""
        middle = tuple(self.thing().live.get_center())[:3]

        def inside(e):
            t = e.owner if e.op == X.Op.Read else None
            return read(ReadTarget(t.node, t.channel, t.property, t.component, t.captured, self.node)) if t is not None and t.channel != "property" and t.frame is None else None

        return moved(how, X.replace_leaves(middle, inside))

    def now(self, still=False) -> tuple:
        """How it is moved at this line of the script."""
        p, q = self.lies(still)
        got = now([*p, *q], "what is held")
        return tuple(got[:3]), tuple(got[3:])

    def middle(self) -> np.ndarray:
        """Where its middle is at this line of the script in its own place, whatever hand has it."""
        self.bare = True
        try:
            return now(tuple(self.thing().get_center())[:3], "a place")
        finally:
            self.bare = False

    def groups(self, groups: list) -> list:
        """Points of the thing's own surroundings as the hand has them at this line of the script (`membership.to_scene`)."""
        from palladion.mobject.frame import Frame

        if self.bare or not self.hands:
            return groups
        p, q = self.now()
        if not np.any(np.abs([*p, *q[1:]]) > 1e-12):
            return groups
        at = Group()
        at.translation, at.rotation = tuple(map(float, p)), tuple(float(v) for v in (*q[1:], q[0]))
        return Frame(at).map_groups(groups)


def held(thing) -> Held | None:
    """What is known of a thing that some hand has or had, or of what it is a part of."""
    while _ANY[0] and thing is not None:
        if (got := thing.__dict__.get("_lent")) is not None:
            return got
        thing = membership.owner_of(thing)
    return None


def holding(thing) -> Held:
    """From here on a hand may have it."""
    thing = thing.__dict__.get("_real", thing)
    if (got := held(thing)) is not None:
        return got
    if membership.scene_affine(thing) is not None:
        a, b = membership.scene_affine(thing)
        if not (np.asarray(a).dtype != object and np.allclose(a, np.eye(3)) and not any(isinstance(v, X.Expr) or abs(v) > 1e-12 for v in b)):
            raise NotImplementedError(f"{thing!r} is a part of what is moved or turned as a whole, and a hand can't take it out of that: give the hand the whole, or add the part to the scene by itself")
    got = thing.__dict__["_lent"] = Held(thing)
    _ANY[0] = membership.HELD[0] = True
    return got


def place(compiler) -> None:
    """Puts what is held into the groups that go with the hands, for one compile (`timeline/compile.py`)."""
    if not _ANY[0]:
        return
    from palladion.mobject.handle import family_nodes

    for h in {id(h): h for h in compiler.__dict__.get("_reached") or compiler._declaring_handles()}.values():
        of = h.__dict__.get("_lent")
        if of is None or not of.hands or of.thing() is not h:
            continue
        nodes = [n for n in family_nodes([h], "holds") if not isinstance(n, Tracker)]
        ids = set(map(id, nodes))
        nodes = [n for n in nodes if n.parent is not None and id(n.parent) not in ids]
        if not nodes:
            continue
        if len({id(n.parent) for n in nodes}) > 1:
            raise NotImplementedError(f"{h!r}, which a hand holds, is in several groups at once")
        parent, node = nodes[0].parent, of.node
        compiler.core.enroll(node)
        (node.translation, q) = of.lies()
        node.rotation = (*q[1:], q[0])
        first = min(i for i, c in enumerate(parent.children) if id(c) in ids)
        rest = [c for c in parent.children if id(c) not in ids]
        for n in nodes:
            n.parent = node
        node.children[:] = nodes
        node.parent = parent
        parent.children[:] = [*rest[:first], node, *rest[first:]]
