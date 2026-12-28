"""Things that hands take, carry and put down, of drawn figures and of solid ones: `{"right hand": {"at": cup, "holds": cup}}`, and later
`{"right hand": {"holds": None}}`.

What is held keeps its own place, turn and size, as the author gave it and goes on animating it, and lies in a group put round it when the
timeline is compiled (`place`), as `mobject/world.py` puts one round what stands at a distance. That group's transform is `Held.lies`: while a
hand has the thing, the hand's, times how the thing lay in it when it was taken; else where it was last put, which is nowhere else before the
first hand. So who reads where the thing is reads the truth, before, meanwhile and after.

What it follows from are values of each hand that ever has it (`Held.values`): when it took the thing, how that lies in it, and where it put it down.
An act sets those of its own figure's hands alone, at the moment that a hand arrives (`Hands._through_hands`), so two figures who hand something
over may do so in two acts of one play. In the film a hand has the thing from the frame in which its taking is another than in the frame before
(`Held._kept`), whichever act of whichever play said so, and it is taken from where hand and thing then are, whatever else moved them on the way: so
nothing jumps as a hand takes it or lets go. For the lines of the script takings have numbers that grow through the film (`When`), and the hand whose
last one is the highest has it, unless that was ended.

A hand that was sent to a thing and then has it would follow itself. So the hand goes on being where the thing lay by itself, or in the hands that had it
before; while one has it that first took it later, it goes by where the thing was a frame ago (`Held.aside`). A look at it goes by the hand as it is but
for looks.

`Hands` is what both kinds of figure do with it. What of it is a body's own, how it stands at a second of an act, how its hand has a thing and how it is held
on its way, each says for itself (`Hands._foresees`, `_gripped`, `_brings`)."""

from __future__ import annotations

import contextlib
import functools
import itertools
import math
import sys
import weakref
import zlib
from typing import Mapping

import numpy as np

from palladion import expr as X
from palladion.core import Group, Tracker
from palladion.core.nodes import ReadTarget
from palladion.expr import read
from palladion.mobject import membership
from palladion.mobject.edits import _family
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.timeline.animation import _walk
from palladion.timeline.stepped import Stepped

from .pose import Pose
from .reads import _script, both, current_value, now, once, staged, write

_FIGURES: weakref.WeakSet = weakref.WeakSet()
_HELD: weakref.WeakSet = weakref.WeakSet()
_ANY = [False]  # whether a hand of this process has ever held anything: who holds nothing pays nothing
#: What an act moves of a hand that takes a thing: the number of its taking, 0 while it has it not; the number of the last taking that it ended; how the
#: thing lies there; where it took it, and later where it put it down; how it is on it; and how it uses it, by what of the thing is put at places and how the hand is
#: turned for that, if it does; and how far it has gone in the hand since that took it, up from the fingers into the palm: it goes back there before it is put down (`Hands._settles`).
TOOK, LEFT, IN, AT, GRIP, USE, MID, SLID = "took", "left", "in", "at", "grip", "use", "mid", "slid"
_LIES = (0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0)
REST = {TOOK: (0.0,), LEFT: (0.0,), IN: _LIES, AT: _LIES, GRIP: (0.0,) * 12, USE: (0.0,) * 10, MID: (0.0,) * 4, SLID: (0.0,) * 3}
#: Of a thing whose own place goes by another's, a cup on a tray: whether it does so again since the hand put it down, and of each node of it where it was by
#: itself as the hand took it, and where what it goes by would have had it as that put it down (`Held._ride`).
RIDE = "ride"
#: And what the film has of the thing: which hand has it, how it lies there, where it lies by itself; where it was in the frame before, and how far that
#: was from where the still twin of the hand had it; and the taking of each hand in the frame before.
WHO, SEEN, OFF, WAS = "who", "seen", "off", "was"
#: Its own middle as the hand that has it took it, by which that hand goes from then on (`Held.aside`), and the last one that no line of the script has moved in the
#: frame of the taking (`Held._as_taken`).
MIDDLE, LATE, STOOD = "middle", "late", "stood"
#: And how it was moved from its own place in the frame before, where a line of the script moves it at a moment for which the script can't say that (`_go_along`).
AGO = "ago"
#: Of what it is attached to: the place where, and how that is turned.
LIMB = "limb"
#: Of a drawn hand that took it: what the hand's own turn is told against since then, how far it was from the hand's joint, as that is turned, and the
#: number of the taking (`hands`).
KEEP = "keep"
#: The hand that has it or had it last.
HAD = "had"
#: What stands for the name of a hand in what a thing is attached to (`attached.Carrier`).
NAME = "carries"




class Thing:
    """What a pose says that a hand holds."""

    def __init__(self, of):
        self.of = of.__dict__.get("_real", of)
        worn(self.of)
        if self.of not in Lay.named:
            Lay.named.add(self.of)
            Lay.names += 1

    def __eq__(self, other) -> bool:
        return isinstance(other, Thing) and other.of is self.of

    def __hash__(self) -> int:
        return hash(id(self.of))

    def __repr__(self) -> str:
        return repr(self.of)

    @property
    def box(self) -> tuple | None:
        return _box(self.of)


class Spot:
    """A place on what a hand holds: a part of that, or a point of the scene on it as it is at the line of the script where it is asked."""

    def __init__(self, at):
        from palladion.mobject.values import as_point, fold

        self.at = at.__dict__.get("_real", at) if hasattr(at, "live") else tuple(fold(v) for v in as_point(at, "with"))
        self.lay = lay(self.at)
        self._by = tuple(id(v) if isinstance(v, X.Expr) else v for v in self.at) if isinstance(self.at, tuple) else id(self.at)

    def __eq__(self, other) -> bool:
        return isinstance(other, Spot) and other._by == self._by

    def __hash__(self) -> int:
        return hash(self._by)

    def on(self, of: "Held") -> np.ndarray:
        """Where on the thing that is, in the thing's own place."""
        if not isinstance(self.at, tuple) and held(self.at) is of:
            return of.own(self.at.get_center)
        return on_it(of, self.lay, now(self.at if isinstance(self.at, tuple) else self.at.get_center(), "a place on a thing"))


class Lay:
    """How things stood at the line of the script that says a point on one of them in numbers, for who comes to it later: which one that is nobody knows yet.
    So of what hands have it is kept here, and before anything is next edited or played all is asked that poses have hands hold, or that is on the stage (`_about_to`)."""

    #: `{a handle: [(how many such points had been said, which time of asking it was, its own points in its own place then)]}`.
    stood: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
    named: weakref.WeakSet = weakref.WeakSet()  # what poses have hands hold
    #: How many such points there were, and how many were named: ever, for those of an earlier scene go whenever Python throws them away, which is no news to this one.
    said, names = 0, 0
    asked, times = (0, 0), 0  # by how many of both all has been asked; and how often

    def __init__(self):
        from palladion.ir.diagnostics import DiagnosticError

        Lay.said += 1
        self.nth, self.hands = Lay.said, {}
        membership.CHANGES[:] = [_about_to]
        for of in all_held():
            if of.hands and all(f() is not None for f, _ in of.hands):
                with contextlib.suppress(DiagnosticError):  # one that is in another scene, or of which nobody knows here where it is
                    self.hands[of] = of.now()

    def then(self, h) -> tuple:
        """When a handle was first asked for its points after that line, and those; None if it wasn't."""
        return next(((time, p) for n, time, p in Lay.stood.get(h, ()) if n >= self.nth), (math.inf, None))

    def on(self, of: "Held", p) -> np.ndarray:
        """Where a point of that line is on a thing as it is now, in the thing's own place."""
        p = np.array(moved(back(self.hands.get(of, (_LIES[:3], _LIES[3:]))), tuple(map(float, p))))
        its = {h: self.then(h) for h in _family([of.thing()])}
        first = min(time for time, _ in its.values())  # what was added to it later was asked when the rest had been moved
        went = [(was, b) for h, (time, was) in its.items() if was is not None and time == first and (b := _own_points(h)) is not None]
        went = [(a, b) for a, b in went if len(a) == len(b) > 0]  # what has been drawn anew since tells nothing
        return _gone_along(*map(np.concatenate, zip(*went)), p) if went else p


def _about_to() -> None:
    """Something is to be edited, or a play begins (`membership.CHANGES`)."""
    if Lay.asked == (said := (Lay.said, Lay.names)):
        return
    Lay.asked, Lay.times = said, Lay.times + 1
    for h in _family([*Lay.named, *(h for h in staged() if not getattr(h, "_SETS_VALUES", False))]):
        kept = Lay.stood.setdefault(h, [])
        if (not kept or kept[-1][0] < Lay.said) and not h.__dict__.get("_lazy") and (p := _own_points(h)) is not None:
            kept.append((Lay.said, Lay.times, p))


def _own_points(h) -> np.ndarray | None:
    """Where the points of one handle are at this line of the script by themselves, whatever hand has it; None where nobody knows."""
    from palladion.ir.diagnostics import DiagnosticError

    of, state = held(h), _script()
    try:
        with contextlib.nullcontext() if of is None else of.by_itself():
            return now((h if state is None else state.state(h))._own_points(), "a place").reshape(-1, 3)
    except (DiagnosticError, TypeError, ValueError, NotImplementedError):
        return None


def _gone_along(a, b, p) -> np.ndarray:
    """Where a point is that goes along as points `a` come to be at `b`: turned and sized as a whole, and stretched by what that leaves."""
    x, y = a - a.mean(0), b - b.mean(0)
    H = y.T @ x
    if (size := np.linalg.norm(x)) < 1e-9:
        return p + b.mean(0) - a.mean(0)
    u, _, v = np.linalg.svd(H + 1e-9 * np.linalg.norm(H) * np.eye(3))  # what a line or a flat drawing leaves open is turned as little as can be
    R = u @ np.diag([1.0, 1.0, np.linalg.det(u @ v)]) @ v
    A = float(np.sum(R * H)) / size ** 2 * R
    return b.mean(0) + (A + np.linalg.lstsq(x, y - x @ A.T, rcond=1e-6)[0].T) @ (p - a.mean(0))


def lay(point) -> Lay | None:
    """For a point on a thing in numbers, how all lay as that was said; None of any other, which is what it then is."""
    return Lay() if isinstance(point, tuple) and not any(isinstance(v, X.Expr) for v in point) else None


def on_it(of: "Held", lay: Lay | None, p) -> np.ndarray:
    """Where a point of the scene is on a thing, in the thing's own place: a point of the line that `lay` is of, or of this one."""
    return np.array(moved(back(of.now()), tuple(map(float, p)))) if lay is None else lay.on(of, p)


WORN = 1e-3  # the number of the taking of what a part of a figure has on it as the film begins
PLAY = 1000.0  # the takings of a play are numbered from this times its place in the script on, by their seconds


_PLAYED: weakref.WeakSet = weakref.WeakSet()  # when the acts are played that the script has come to


class When:
    """When an act is played: by which play of the script, how many seconds after that begins, and how long each of its own seconds then is. Until a
    line plays it nobody knows.

    **Who has what is worked out once, by the state that all which is over by an act's start has left** (`ScriptState.played`). Of the acts that go on
    beside it, it asks (`asks`): as soon as one of these is worked out in its turn, or again, and has another answer, so is this one."""

    def __init__(self, figure):
        self.figure = weakref.ref(figure)
        self.play, self.later, self.slow, self.paced = None, 0.0, 1.0, None
        self.over: frozenset = frozenset()  # the acts of its play that are over as it begins: what they did is in the state it begins from
        self.others: dict = {}  # and the numbers that the hands of others had by then: `Hands._counted`
        self.begun = False
        self._asked: list = []  # what it went by of the others: `[(the question, its answer, how near to that another is the same)]`
        self._whom: set = set()  # and those of them that it asked for all that they do (`goes_by`)
        self._beside: dict = {}  # by a figure, those of it (`others_of`)
        self.act = None  # the act, for these

    def comes(self, play: int, later: float, slow: float = 1.0, paced: tuple | None = None) -> None:
        """The script has come to the play of it. Every act of a play knows that before any of them is worked out. `paced`: of one that doesn't go evenly, the play's
        second at one of its own, and its own at one of the play's."""
        self.play, self.later, self.slow, self.paced = play, float(later), float(slow), paced
        self.over, self.others, self.begun, self._asked, self._whom, self._beside = frozenset(), {}, False, [], set(), {}
        _PLAYED.add(self)
        for of in _HELD:  # a timeline that is a scene's own is come to at every writing of it
            for did in (of.plans, of.takings, of.meant):
                did.pop(self, None)

    def begins(self, over) -> None:
        """The script has come to its start, and all of the play that is `over` by then has been."""
        self.over, self.others, self.begun = frozenset(over), {}, True

    def seconds(self, t: float) -> float:
        """The play's second at one of the act's."""
        return self.later + self.slow * t if self.paced is None else self.paced[0](t)

    def own(self, t: float) -> float:
        return (t - self.later) / self.slow if self.paced is None else self.paced[1](t)

    def told(self, second: float) -> float:
        """The second of its ways at one of the play's, as the act is played (`Act._told_at`); less than 0 before it begins."""
        if self.paced is not None:  # its own seconds are those of its ways
            return self.own(second) if second >= self.later else second - self.later
        own, act = self.own(second), self.act()
        return own if own < 0 or not act.seconds else act._told_at(own / act.seconds)

    def beside(self, other: "When") -> bool:
        """Whether another act is in the same play and does what it does not before this one."""
        return other is not self and self.play is not None and other.play == self.play and other not in self.over

    def asks(self, question, near: float = 1e-7):
        """What `question()` gives, a place or None, of what others do; it is asked again as they are worked out (`stale`), and is the same if no number is further off than `near`."""
        self._asked.append((question, got := question(), near))
        return got

    def others_of(self, figure) -> list:
        """When the acts of another figure are played that go on beside this one, the first of them first; what they do is known as they were last worked out."""
        me = figure._me
        if me not in self._beside:
            its = [w for w in list(_PLAYED) if self.beside(w) and w.act is not None and (a := w.act()) is not None and "_going" in a.__dict__ and (f := w.figure()) is not None and getattr(f, "_me", None) is me]
            self._beside[me] = sorted(its, key=lambda w: (w.later, len(w.act()._going)))
        return self._beside[me]

    def goes_by(self, other: "When", what: str, rate: int, of=lambda control: True, near: float = 1e-7) -> None:
        """It goes by what an act beside it does, looked at `rate` times a second of the play, and is worked out anew if the ways of those controls are found to go otherwise then, by more than `near`. `what`: a name of `of`."""
        if (id(other), what) not in self._whom:
            self._whom.add((id(other), what))
            name = lambda c: float(zlib.crc32(f"{c[0]} {c[1] if isinstance(c[1], str) else c[1][0]}".encode()) % 9973)  # noqa: E731  a goal is another each time that its act is worked out

            def does():
                if (a := other.act()) is None:
                    return None
                t = np.array([other.told(k / rate) for k in range(math.ceil(other.seconds(a._whole) * rate) + 1)])
                ways = {c: w for c, w in a._going.items() if of(c)}
                return [t, tuple(map(name, ways)), *(np.asarray(w(np.clip(t, 0.0, a._whole)), float) for w in ways.values())]

            self.asks(does, near)

    def anew(self) -> None:
        self._asked, self._whom, self._beside = [], set(), {}

    def stale(self) -> bool:
        """Whether anything that it went by is otherwise by now."""
        for question, was, near in self._asked:
            if (now_ := question()) is None or was is None:
                if now_ is not was:
                    return True
            elif [*map(len, now_)] != [*map(len, was)] or not np.allclose([v for p in now_ for v in p], [v for p in was for v in p], atol=near):
                return True
        return False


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


_COUNT = itertools.count()


def _goes_by() -> set:
    """Which hands go by which others while these have a thing that the first are on: `(the thing, the one, the other that had it before)`. A hand that
    first took a thing after another did goes by it. But two who trade two things would each go by the other, so of the pairs, by when the later hand took
    its thing, each that closes a ring is left out: that hand goes by where the thing was a frame ago."""
    pairs = []
    for of in sorted(_HELD, key=lambda h: h.nth):
        first = {n: t for n in range(1, len(of.hands) + 1) if (t := of.first(n)) < float("inf")}
        pairs += [(first[a], of.nth, a, b, of) for a in first for b in first if first[b] < first[a]]
    out, by = set(), {}
    who = lambda of, n: (id(of.hands[n - 1][0]()), of.hands[n - 1][1])  # noqa: E731

    def leads(a, b, seen) -> bool:
        return a == b or any(leads(c, b, seen | {c}) for c in by.get(a, ()) if c not in seen)

    for _, nth, a, b, of in sorted(pairs, key=lambda p: p[:4]):
        if not leads(who(of, b), who(of, a), {who(of, b)}):
            by.setdefault(who(of, a), set()).add(who(of, b))
            out.add((nth, a, b))
    return out


class Held:
    """What is known of a thing that a hand holds at some time of the film."""

    def __init__(self, thing):
        self.thing = weakref.ref(thing)
        self.nth = next(_COUNT)
        _HELD.add(self)
        self.node = Group(type_name="Held")
        setattr(self.node, "_moves_with", self)
        self.hands: list = []  # (the figure, its hand), by their numbers from 1, and among them what it is attached to (`attached.Carrier`)
        self.carriers: list = []  # these
        self.takings: dict = {}  # the numbers that each act has for the takings of each hand
        #: What acts say of it, for those of the same play: when each of their hands takes it, `{an act's When: [(a hand's number, the seconds at which it
        #: takes it, its place by the seconds)]}`.
        self.plans: dict = {}
        #: And from before any of them is worked out who takes it when: `{an act's When: [(the figure, its hand, the second of that act)]}`.
        self.meant: dict = {}
        self.asked: set = set()  # by which twins of the hand that has it its place is being asked
        self.bare = False  # while its own place is asked, whatever hand has it
        self.unsure = False  # whether any that took it couldn't say where its own middle was then: the film alone knows
        self.lined = False  # whether a line of the script, which takes no time, moves it since a hand may have it, in the film that is being compiled (`lines`)
        state = _script()
        over = [] if state is None else state._taken[:-1] if state._acting[0] else state._taken
        self.before = frozenset(id(x) for play in over for x in _walk(play))  # what was played before a hand ever had it
        self.foreseen: tuple | None = None  # while others ask for a later second of an act: how it is moved then
        self.rest = dict(REST)
        self.rode: dict = {}  # by which numbers these go, `RIDE` (`_says_rides`)
        self.rides: list = []  # the nodes of it whose place goes by something else, each with that place, and as the script has it after what it has played
        self.box = _box(thing)
        self.size = .5 * math.hypot(*self.box) if self.box else 0.0
        self.values: dict = {}  # (a hand's number, which, i): a tracker
        self.kept = {(k, i): ValueTracker(v) for k, vs in ((WHO, (0.0,)), (HAD, (0.0,)), (IN, _LIES), (AT, _LIES), (SEEN, _LIES), *((k, (0.0,) * 3) for k in (OFF, MIDDLE, LATE, STOOD))) for i, v in enumerate(vs)}
        self._stepped = Stepped(self._kept, hold=True)
        for t in self.kept.values():
            t.node._stepped = self._stepped
        self._ride()

    def _ride(self) -> None:
        """What stands on a thing that moves goes with that until a hand takes it from there, and again once it is put back: a hand's way and the tray's
        are not both its. So its own place is what it goes by only while it does; meanwhile it is where it was as it was taken."""
        for h in self.thing().get_family():
            if h.node is None or membership.owner_of(h) is not None and h is not self.thing() or any(h.node is n for n, *_ in self.rides):
                continue
            if not _supports(place := h.node.base("translation"), h):
                continue
            j = len(self.rides)
            for i in range(1 + 6 * j if j else 0, 7 + 6 * j):
                t = self.kept[RIDE, i] = ValueTracker(float(i == 0))
                t.node._stepped = self._stepped
                self.rode[i] = ValueTracker(float(i == 0))
                for m in (t, self.rode[i]):
                    m.node._says_now = lambda i=i: (self.rides_now()[i], 0.0)
            for i in range(4):
                self.kept[AT, 3 + i].node._says_now = lambda i=i: (self._put_now()[i], 0.0)
            node, *shadow = both(h.node)
            self.rides.append((node, place, shadow[0].base("translation") if shadow else place))
            self.rest[RIDE] = (-1.0, *[0.0] * (6 * len(self.rides)))
            self.values |= {(n, RIDE, i): ValueTracker(self.rest[RIDE][i]) for n in range(1, len(self.hands) + 1) for i in range(len(self.rest[RIDE])) if (n, RIDE, i) not in self.values}
            for n in (node, *shadow):
                n.translation = self._own_place(j, n.base("translation"))
            self._says_rides()

    def _says_rides(self) -> None:
        """By which `RIDE` its nodes go: as the film has kept it, but where an act knows how all was as it took it or put it down (`MID`), as that says: a line after it may
        move what it stands on in the very frame in which the film first has the hand."""
        who = X.where((has := self._has()) > .5, has, self._last())
        for i, t in self.rode.items():
            v = self.kept[RIDE, i].node.read("value", 0)
            for n in range(1, len(self.hands) + 1):
                v = X.where(X.eq(who, float(n)) & (self._value(n, MID, 3) > .5) & (self._value(n, RIDE, 0) > -.5), self._value(n, RIDE, i), v)
            write(t.node, "value", (v, 0.0))

    def _own_place(self, j: int, place) -> tuple:
        """Where one of its nodes is by itself, `place` being where what it goes by has it."""
        ride = lambda i: self.rode[i].node.read("value", 0)  # noqa: E731
        q = self._pose(AT)[1]
        goes = turned((q[0], -q[1], -q[2], -q[3]), tuple(p - ride(4 + 6 * j + i) for i, p in enumerate(place)))  # as it lies now, turned as it was put down
        return tuple(ride(1 + 6 * j + i) + X.where(ride(0) > .5, v, 0.0) for i, v in enumerate(goes))

    def rides_now(self) -> list:
        """What is known of that at this line of the script, as `RIDE` has it."""
        return once((id(self), "rides"), self._rides_now)

    def _began(self) -> list:
        """As `RIDE` has it that no hand has ever had it: it goes by what it stands on."""
        return [1.0, *[0.0] * (len(self.rest[RIDE]) - 1)]

    def _rides_now(self) -> list:
        if not (last := (n := self.who_now()) or self._number(self._last())):
            return self._began()
        row = now([self._value(last, RIDE, i) for i in range(len(self.rest[RIDE]))], "where a thing is by itself").tolist()
        row = self._began() if row[0] < 0 else row  # one that had it before it stood there
        return [0.0 if n else row[0], *row[1:]]

    def _put_now(self) -> list:
        n = self.who_now() or self._number(self._last())
        return now([self._value(n, AT, 3 + i) for i in range(4)], "how a thing lies").tolist() if n else list(_LIES[3:])

    def places_now(self) -> list:
        """Where each of its nodes that go by something else is by itself at this line, and where that has it, one after the other."""
        return [now(v, "a place").tolist() for j, (_, _, place) in enumerate(self.rides) for v in (self._own_place(j, place), place)]

    def lets(self, node) -> None:
        """A copy of a node of it goes by nothing of this one's: what is known of its own place is in numbers there."""
        if not self.rides:
            return
        by = {(id(self.rode[i].node), 0): v for i, v in enumerate(self.rides_now())} | {(id(self.kept[AT, 3 + i].node), 0): v for i, v in enumerate(self._put_now())}

        def known(e):
            return by.get((id(e.owner.node), e.owner.component)) if e.op == X.Op.Read and e.owner.channel == "property" else None

        node.translation = tuple(fold(v) for v in X.replace_leaves(node.base("translation"), known))

    def carrier(self, to, upright: bool, by: tuple | None = None):
        """What `to` is as one that has it, a hand's `by` putting it there or a line of the script."""
        from .attached import Carrier

        got = next((c for c in self.carriers if c.to is to and c.upright is upright and c.by == by), None)
        if got is None:
            self.carriers.append(got := Carrier(self, to, upright, by))
        return got

    def leans(self) -> tuple:
        """Where a figure that is asked for a later second of an act has its parts by then that this is attached to."""
        return tuple((i, c.foreseen) for i, c in enumerate(self.carriers) if c.foreseen is not None)

    def attached_now(self):
        """What it is attached to at this line, also while a hand has it that took it from there; None for nothing."""
        rows = [(took, n) for n, (f, _) in enumerate(self.hands, 1) if (c := f()) in self.carriers and (took := self.number_now(n, TOOK)) > self.number_now(n, LEFT)]
        return self.hands[max(rows)[1] - 1][0]() if rows else None

    def number_now(self, n: int, which: str) -> float:
        """The number of a taking of one of them at this line, or of its end."""
        return float(now([current_value(self.values[n, which, 0])], "a hand")[0])

    def goes_by(self) -> set:
        """The ids of the nodes by which it goes where no hand has it: its own, those that these read, what they are in, and what it is attached to."""
        return {*self._by([n for c in self.carriers for n in c.nodes()])}

    def _by(self, more=()) -> dict:
        out, stack = {}, [*more, *(h.node for h in self.thing().get_family() if h.node is not None)]
        while stack:
            if id(n := stack.pop()) not in out:
                out[id(n)] = n
                stack += [e.owner.node for _, es in n.authored_exprs() for e in X.leaves(*es) if e.op == X.Op.Read]
                stack += [n.parent] if n.parent is not None else []
        return out

    def stands_still(self) -> bool:
        """Whether nothing but the script's edits moves it as it lies by itself, or what it stands on: neither time nor an updater, nor a hand that has that."""
        state, by = _script(), self._by()
        moved = {id(h.node) for h in state.with_updaters()} if state is not None else set()
        return not (moved & {*by}) and not rides_on(self, attached=False) and not any(e.op == X.Op.Time for n in by.values() for _, es in n.authored_exprs() for e in X.leaves(*es))

    def back_on(self, lies: tuple, own: list) -> bool:
        """Whether it is put back on what its place went by, and goes with that again: it `lies` so then, its nodes being at `own` by themselves, and is
        no farther from that than it was as it stood there, but for its own size."""
        on_ = {id(h): h for _, place, _ in self.rides for h in _supports(place, self.thing())}
        then = [_corners(h) for h in on_.values()]
        with moved_so(dict.fromkeys(of for of in all_held() if of.foreseen is not None)):  # as it is at this line
            middle, (now_, by), was = self.own(self.thing().get_center), np.mean(np.reshape(self.places_now(), (-1, 2, 3)), axis=0), [_corners(h) for h in on_.values()]
        put = np.array(moved(lies, middle + np.mean(own, axis=0) - now_))
        far = lambda p, box: float(np.linalg.norm(np.maximum(0.0, np.maximum(box[:3] - p, p - box[3:]))))  # noqa: E731
        return any(far(put, b) <= far(middle + by - now_, a) + self.size + 1e-9 for a, b in zip(was, then))

    def _kept(self, dt: float) -> list:
        """The steps of one updater. In the frame after another hand has it, or none, how it lies there is worked out from where hand and thing were as
        that hand arrived, and from then on it goes along: what these read of each other is as the frame before left it (`Node.step`)."""
        self.begins()
        was, last = self.kept[WHO, 0].node.read("value", 0), Tracker()
        last.value = self.kept[WHO, 0].node.base("value")
        who = last.read("value", 0)
        told, took = who, [self._value(n, TOOK, 0) for n in range(1, len(self.hands) + 1)]
        for n, t in enumerate(took, 1):  # it let go
            told = X.where(X.eq(who, float(n)) & (t <= 0), 0.0, told)
        for n, t in enumerate(took, 1):
            told = X.where((t > 0) & (abs(t - self.kept[WAS, n].node.read("value", 0)) > 1e-3), float(n), told)
        before, changed = self._along(enumerate(self.hands, 1), False), abs(who - was) > .5
        lies, there, limbs = self._pose(IN), before, {}
        for i, (f, hand) in enumerate(self.hands, 1):  # what it is attached to goes by nothing of this, and is not read as the frame before had it: so that is kept
            if f() in self.carriers:
                limbs[i] = [self._kept_of(LIMB, i, k).node.read("value", 0) for k in range(7)]
                before = tuple(tuple(X.where(X.eq(was, float(i)), a, b) for a, b in zip(x, y)) for x, y in zip(self._pose(SEEN), before))
        for i, (f, hand) in enumerate(self.hands, 1):
            p, q = on(back(pose(limbs[i]) if i in limbs else f()._limb_at(hand, False)), before)
            lies = tuple(tuple(X.where(X.eq(who, float(i)), a, b) for a, b in zip(x, y)) for x, y in zip((tuple(v - self._value(i, SLID, k) for k, v in enumerate(p)), q), lies))
        had = self.kept[HAD, 0].node
        out = [(last, lambda s: (told, 0.0)), (self.kept[WHO, 0].node, lambda s: (who, 0.0)), (had, lambda s: (X.where(~self.free(who), who, s.value[0]), 0.0))]
        out += [(self.kept[WAS, n].node, lambda s, t=t: (t, 0.0)) for n, t in enumerate(took, 1)]
        for which, when, new in ((IN, who > .5, lies), (AT, who > -1.0, before)):  # a hand that takes it goes on being where it was then
            for i, v in enumerate((*new[0], *new[1])):
                out.append((self.kept[which, i].node, lambda s, when=when, v=v: (X.where(changed & when, v, s.value[0]), 0.0)))
        middle = tuple(self.kept[LATE, i].node.read("value", 0) for i in range(3))
        for n in range(1, len(self.hands) + 1):
            middle = tuple(X.where(X.eq(who, float(n)), self._as_taken(n, i), v) for i, v in enumerate(middle))
        own = self.seen((_LIES[:3], _LIES[3:])) if self.unsure else ()
        if not own:
            pass
        elif self.rides:  # how far that is from the place by which it goes, both of the frame before: what is read of the thing here is that
            out += [(self.kept[STOOD, i].node, lambda s, v=v: (v, 0.0)) for i, v in enumerate(self._stands())]
            own = tuple(a - self.kept[STOOD, i].node.read("value", 0) for i, a in enumerate(own))
        elif self.lined:
            out += [(self.kept[STOOD, i].node, lambda s, v=v: (v, 0.0)) for i, v in enumerate(own)]
            own = tuple(self.kept[STOOD, i].node.read("value", 0) for i in range(3))
        out += [(self.kept[LATE, i].node, lambda s, v=v: (v, 0.0)) for i, v in enumerate(own)]
        out += [(self.kept[MIDDLE, i].node, lambda s, v=v: (X.where(changed & (who > .5), v, s.value[0]), 0.0)) for i, v in enumerate(middle)]
        calm = self._along(enumerate(self.hands, 1), True)
        out += [(self.kept[SEEN, i].node, lambda s, v=v: (v, 0.0)) for i, v in enumerate((*there[0], *there[1]))]
        out += [(self.kept[OFF, i].node, lambda s, v=a - b: (v, 0.0)) for i, (a, b) in enumerate(zip(moved(there, middle), moved(calm, middle)))]  # of its middle, for a hand may be turned otherwise too
        if self.rides:
            again = X.lift(0.0)
            for n in range(1, len(self.hands) + 1):
                again = X.where(X.eq(was, float(n)), self._value(n, RIDE, 0), again)
            rows = [X.where(who > .5, 0.0, again), *(v for j, (_, place, _) in enumerate(self.rides) for v in (*self._own_place(j, place), *place))]
            out += [(self.kept[RIDE, i].node, lambda s, v=v: (X.where(changed, v, s.value[0]), 0.0)) for i, v in enumerate(rows)]
        if (AGO, 0) in self.kept:
            out += [(self.kept[AGO, i].node, lambda s, v=v: (v, 0.0)) for i, v in enumerate(v for p in self._pose(SEEN) for v in p)]
        for n in limbs:
            f, hand = self.hands[n - 1]
            out += [(self.kept[LIMB, n, i].node, lambda s, v=v: (v, 0.0)) for i, v in enumerate(v for p in f()._limb_at(hand, False) for v in p)]
        for n, (f, hand) in enumerate(self.hands, 1):
            if (KEEP, n, 0) in self.kept:
                as_taken = changed & X.eq(who, float(n))
                off = moved(on(back(f()._limb_at(hand, False)), before), middle)
                for i, v in enumerate((off[0], off[1], f()._keeps(hand), took[n - 1])):
                    out.append((self.kept[KEEP, n, i].node, lambda s, when=as_taken, v=v: (X.where(when, v, s.value[0]), 0.0)))
        return out

    def free(self, who):
        """Whether no hand has it, `who` being the number of who does: nobody, or what it is attached to."""
        out = X.eq(who, 0.0)
        for n, (f, _) in enumerate(self.hands, 1):
            if f() in self.carriers:
                out = out | X.eq(who, float(n))
        return out

    def _as_taken(self, n: int, i: int):
        """Where its own middle is as a hand takes it: as the act knows that, and where that can't, as the film has it, but for what a line of the script right after
        the taking does with it in the same frame."""
        if not self.unsure:
            return self._value(n, MID, i)
        film = self.kept[LATE, i].node.read("value", 0) + (self._stands()[i] if self.rides else 0.0)
        return X.where(self._value(n, MID, 3) > .5, self._value(n, MID, i), film)

    def _stands(self) -> tuple:
        """Where what it goes by has it, of several drawings the mean."""
        them = [self._own_place(j, place) for j, (_, place, _) in enumerate(self.rides)]
        return tuple(sum(p[i] for p in them) / len(them) for i in range(3))

    def _kept_of(self, *which) -> ValueTracker:
        """Another of the film's values of it."""
        if which not in self.kept:
            self.kept[which] = ValueTracker(0.0)
            self.kept[which].node._stepped = self._stepped
        return self.kept[which]

    def ago(self) -> list:
        """How it was moved in the frame before a change that takes no time, as that begins: the sixteen numbers of its group."""
        if (AGO, 0) not in self.kept:
            for i, v in enumerate(_LIES):
                self.kept[AGO, i] = ValueTracker(v)
                self.kept[AGO, i].node._stepped = self._stepped
        p, q = pose([self.kept[AGO, i].node.read("value", 0, captured=True) for i in range(7)])
        return [x for v in np.eye(3).tolist() for x in (*turned(q, v), 0.0)] + [*p, 1.0]

    def number(self, figure, hand: str) -> int:
        for i, (f, h) in enumerate(self.hands, 1):
            if f() is figure and h == hand:
                return i
        with membership.one_edit():
            return self._another(figure, hand)

    def _another(self, figure, hand: str) -> int:
        self.hands.append((weakref.ref(figure), hand))
        n = len(self.hands)
        self.values |= {(n, k, i): ValueTracker(v) for k, vs in self.rest.items() for i, v in enumerate(vs)}
        self._says_rides()
        self.kept[WAS, n] = ValueTracker(0.0)
        self.kept[WAS, n].node._stepped = self._stepped
        figure._at_hand(hand)
        if hasattr(figure, "_keeps"):
            for i in range(4):
                t = self.kept[KEEP, n, i] = ValueTracker(0.0)
                t.node._stepped = self._stepped
                t.node._says_now = lambda i=i: (self._kept_now(n, i), 0.0)
        for f in _FIGURES:  # who looks at it or reaches for it goes by this hand too from now on
            f._unsettled = True
        return len(self.hands)

    def begins(self) -> None:
        """Before the first frame it is as it was given: in the hand that has it then, or where that put it."""
        for c in self.carriers:
            c.settles()
        at = lambda n, which: [float(fold(self.values[n, which, i].node.base("value")[0])) for i in range(len(self.rest[which]))]  # noqa: E731
        count = range(1, len(self.hands) + 1)
        took, who = max(((at(n, TOOK)[0], n) for n in count), default=(0.0, 0))
        left, put = max(((at(n, LEFT)[0], n) for n in count), default=(0.0, 0))
        who = who if took > left else 0
        put = who or (put if left else 0)
        for which, vs in ((WHO, [who]), (HAD, [put]), (IN, at(who, IN) if who else _LIES), (AT, at(put, AT) if put else _LIES), *((k, at(who, MID)[:3]) for k in (MIDDLE, LATE) if who)):
            for i, v in enumerate(vs):
                self.kept[which, i].node.value = (float(v), 0.0)
        if self.rides and (last := who or put):
            for i, v in enumerate(row if (row := at(last, RIDE))[0] >= 0 else self._began()):
                self.kept[RIDE, i].node.value = (0.0 if who and not i else v, 0.0)
        for n in count:
            self.kept[WAS, n].node.value = (at(n, TOOK)[0], 0.0)
            if (KEEP, n, 0) in self.kept:
                for i, v in enumerate((*at(n, GRIP)[:3], max(at(n, TOOK)[0], at(n, LEFT)[0]))):
                    self.kept[KEEP, n, i].node.value = (v, 0.0)

    def _kept_now(self, n: int, i: int) -> float:
        """By what the acts say, how a hand that took it has it at this line of the script."""
        of = [self.values[n, GRIP, i]] if i < 3 else [self.values[n, TOOK, 0], self.values[n, LEFT, 0]]
        return max(now([current_value(t) for t in of], "how a hand has a thing").tolist())

    def _value(self, *of):
        return self.values[of].node.read("value", 0)

    def _has(self):
        """The number of the hand that has it, 0 for none: whose taking is the last, if that isn't ended."""
        who, best = 0.0, 0.0
        for n in range(1, len(self.hands) + 1):
            best = X.maximum(best, self._value(n, LEFT, 0))
        for n in range(1, len(self.hands) + 1):
            took = self._value(n, TOOK, 0)
            who, best = X.where(took > best, float(n), who), X.maximum(best, took)
        return who

    def _last(self):
        """The number of the hand that put it down last, 0 for none."""
        who, best = 0.0, 0.0
        for n in range(1, len(self.hands) + 1):
            left = self._value(n, LEFT, 0)
            who, best = X.where(left > best, float(n), who), X.maximum(best, left)
        return who

    def _pose(self, which: str) -> tuple:
        v = [self.kept[which, i].node.read("value", 0) for i in range(7)]
        return tuple(v[:3]), tuple(v[3:])

    def _along(self, among, still) -> tuple:
        who, lies = self.kept[WHO, 0].node.read("value", 0), self._pose(AT)
        for i, (f, hand) in among:
            p, q = self._pose(IN)
            has, there = X.eq(who, float(i)), on(f()._limb_at(hand, still), (tuple(v + self._value(i, SLID, k) for k, v in enumerate(p)), q))
            lies = tuple(tuple(X.where(has, a, b) for a, b in zip(x, y)) for x, y in zip(there, lies))
        return lies

    def lies(self, still=False) -> tuple:
        """How it is moved from its own place at every moment. `still`: by which twin of the hand (`figures.stage.Figure._part`)."""
        return self._along(enumerate(self.hands, 1), still)

    def aside(self, figure, hand: str) -> tuple:
        """The same for a hand of `figure` that is put on it: of the hands that had it before this one did; what this one has done with it is apart. While it has it,
        it goes on being where the thing was as it took it: one that the script moves in the hand doesn't lead that along, or it would go twice as far."""
        mine = next((n for n, (f, h) in enumerate(self.hands, 1) if f() is figure and h == hand), None)
        others = [(n, of) for n, of in enumerate(self.hands, 1) if n != mine]
        goes = None if mine is None else _goes_by()
        by = lambda n: goes is None or (self.nth, mine, n) in goes  # noqa: E731
        who, lies = self.kept[WHO, 0].node.read("value", 0), self._along([(n, of) for n, of in others if by(n)], True)
        off = tuple(self.kept[OFF, i].node.read("value", 0) for i in range(3))  # but for what its body does, which the frame before knew
        for n in (n for n, (f, _) in enumerate(self.hands, 1) if self._goes_with(f(), figure) and not (f() in self.carriers and f().part() is not None)):
            # Its own other hand leans with this one, and would run after itself; a head only leans, and its hat with it.
            off = tuple(X.where(X.eq(who, float(n)), 0.0, o) for o in off)
        lies = tuple(p + o for p, o in zip(lies[0], off)), lies[1]
        for n, _ in others:
            if not by(n):
                lies = tuple(tuple(X.where(X.eq(who, float(n)), a, b) for a, b in zip(x, y)) for x, y in zip(self._pose(SEEN), lies))
        if mine is not None:
            kept = lambda k, i: self.kept[k, i].node.read("value", 0)  # noqa: E731
            taken = [X.where(X.eq(who, float(mine)), kept(MIDDLE, i), self._as_taken(mine, i)) for i in range(3)]  # in the frame in which it takes it that isn't kept yet
            has = X.eq(self._has(), float(mine))
            lies = tuple(p - X.where(has, v, 0.0) for p, v in zip(lies[0], turned(lies[1], [a - b for a, b in zip(self.seen((_LIES[:3], _LIES[3:])), taken)]))), lies[1]
        return lies

    def first(self, n: int) -> float:
        """The number of a hand's first taking of it."""
        return min((t for of in self.takings.values() for t in of.get(n, ())), default=float("inf"))

    def aside_now(self, figure, hand: str) -> tuple:
        """And at this line of the script."""
        return once((id(self), "aside", id(figure), hand), lambda: self._aside_now(figure, hand))

    def _aside_now(self, figure, hand: str) -> tuple:
        from palladion.ir.diagnostics import DiagnosticError

        n = self.who_now()
        holder, its = self.hands[n - 1] if n else (lambda: None, None)
        if not n or holder() is figure and its == hand:
            p, q = self._told(n, aside=True)
            if n:
                with contextlib.suppress(DiagnosticError):  # one that goes by the time
                    p = tuple(a - b for a, b in zip(p, turned(q, self.middle() - now([self._value(n, MID, i) for i in range(3)], "a place"))))
            return p, q
        still = self.now(True)
        return still if self._goes_with(holder(), figure) else (self.now()[0], still[1])

    def _goes_with(self, one, figure) -> bool:
        """Whether one of those that have it is a figure, or goes with its body: a tray in its other hand."""
        return one is figure or one in self.carriers and figure in one.figures()

    def who_now(self) -> int:
        return self._number(self._has())

    def had_now(self) -> int:
        """The same, and 0 also for what is only attached to something (`attached.Carrier`)."""
        return n if (n := self.who_now()) and self.hands[n - 1][0]() not in self.carriers else 0

    def in_hand(self) -> int:
        """The same, and 0 also for what is attached and for what a part of a figure has on it (`Worn`), which nobody has in a hand."""
        n = self.who_now()
        return n if n and self.hands[n - 1][0]()._puts(self.hands[n - 1][1]) else 0

    @staticmethod
    def _number(of) -> int:
        return round(float(now([of], "a hand")[0]))

    def _told(self, n: int, still=False, aside=False) -> tuple:
        """By what the acts say, how it is moved at this line of the script in the hand of a number, or for 0 where it was put down last; and
        `aside` from what that hand does with it, where it took it."""
        at, carried = n or self._number(self._last()), n and not aside
        lies = tuple(self._value(at, IN if carried else AT, i) for i in range(7)) if at else _LIES
        lies = lies[:3], lies[3:]
        if carried:
            figure, hand = self.hands[n - 1][0](), self.hands[n - 1][1]
            lies = on(figure._limb_now(hand, still) if figure in self.carriers else limb_at(figure, hand, still), (tuple(v + self._value(n, SLID, k) for k, v in enumerate(lies[0])), lies[1]))
        got = now([*lies[0], *lies[1]], "what is held")
        return tuple(got[:3]), tuple(got[3:])

    def seen(self, how: tuple, point=None) -> tuple:
        """Where its middle is, being moved so, or that of a member of it, or a point: an expression."""
        middle = tuple((self.thing() if point is None else point).live.get_center() if point is None or hasattr(point, "get_center") else (*point, 0.0))[:3]

        def inside(e):
            t = e.owner if e.op == X.Op.Read else None
            return read(ReadTarget(t.node, t.channel, t.property, t.component, t.captured, self.node)) if t is not None and t.channel != "property" and t.frame is None else None

        return moved(how, X.replace_leaves(middle, inside))

    def now(self, still=False) -> tuple:
        """How it is moved at this line of the script."""
        return self.foreseen if self.foreseen is not None else once((id(self), "lies", still), lambda: self._now(still))

    def _now(self, still) -> tuple:
        if still in self.asked:  # what a hand of its holder is on goes by where the thing lay, or it would go by itself
            return self._told(self.who_now(), aside=True)
        self.asked.add(still)
        try:
            return self._told(self.who_now(), still)
        finally:
            self.asked.discard(still)

    def wears(self, h, new, lies: list | None) -> None:
        """The script has `h`, it or a member of it, drawn as `new`, which stands as the scene shows it: from here on that is in the hand as `h` was, as the change
        began if `lies` says how that was."""
        from palladion.mobject.copying import _bake
        from palladion.mobject.membership import held as members
        from palladion.mobject.membership import owner_of, undone

        M = np.reshape(self.matrix_now() if lies is None else lies, (4, 4)).T
        for m in new.get_family():
            if owner_of(m) is None:
                _bake(m, {id(m): m}, undone([(M[:3, :3], M[:3, 3])]), members)
        for m in new.get_family():
            m.__dict__["_lent"] = self
            if m.node is not None:
                setattr(m.node, "_lent", self)

    def matrix_now(self) -> list:
        """The same as sixteen numbers, column after column."""
        p, q = self.now()
        return [x for v in np.eye(3) for x in (*turned(q, v), 0.0)] + [*p, 1.0]

    def middle(self, member=None) -> np.ndarray:
        """Where its middle is, or that of a member of it, at this line of the script in its own place, whatever hand has it."""
        return self.own((self.thing() if member is None else member).get_center)

    def own(self, point) -> np.ndarray:
        """The same of a point of it, or of what gives one."""
        with self.by_itself():
            return now((*(point() if callable(point) else point), 0.0)[:3], "a place")

    @contextlib.contextmanager
    def by_itself(self):
        """While it is asked where it is but for the hands."""
        was, self.bare = self.bare, True
        try:
            yield
        finally:
            self.bare = was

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


class Steps:
    """A value that goes from one number to the next at once, as `pose.Way` has one that goes there."""

    def __init__(self, rows: list):
        self.times, self.values = (np.array(v, float) for v in zip(*rows))
        if len(rows) > 1 and self.times[1] <= 0:  # so from its first frame
            self.times, self.values = self.times[1:], self.values[1:]

    def __call__(self, t):
        return self.values[np.maximum(np.searchsorted(self.times, np.asarray(t) + 1e-6, "right") - 1, 0)]

    def at(self, t):
        v = float(self.values[0])
        for a, x in zip(self.times[1:], self.values[1:]):
            v = X.where(t >= float(a) - 1e-6, float(x), v)
        return v


def pose(v) -> tuple:
    """Seven numbers as a place and a turn."""
    return tuple(v[:3]), tuple(v[3:])


class Worn(Owner):
    """What lay on a part of a figure as its author gave it there, `girl["head"].add(hat)`, once a hand takes it: that part has it from the first frame on, as a hand would, and
    others may have it after that and give it back (`{"head": {"wears": hat}}`). So its own place is still said from that part, as large as the figure is, but is nowhere in it."""

    _ANSWERS_ITSELF = True  # by its one member, as the script has that

    def __init__(self, thing, size: float):
        super().__init__(Group(type_name="Worn"))
        self.thing, self.node.scale = thing, (size,) * 3

    @property
    def _submobjects(self) -> list:
        return [] if (thing := self.__dict__.get("thing")) is None else [thing if (state := _script()) is None else state.state(thing)]

    @_submobjects.setter
    def _submobjects(self, to) -> None:
        pass


class Hands:
    """A figure whose hands take things. In its poses `(hand, ("holds", what))` says so, `what.of` the thing, or None; what an act then moves are values
    of the thing's own, `("holds", (of, a hand's number, which, i))` among the figure's controls.

    A figure says besides where a hand is at every moment (`_limb_at`), and `_foresees`, `_gripped` and `_brings`."""

    _BY_WHO_HAS = ("holds", "tip", "aims")  # what a pose says of a hand that means something only by what the hand has: `(hand, (one of these, …))`

    def _value(self, control):
        if control[0] != "holds":
            return super()._value(control)
        of, *which = control[1]  # what is known of a thing in hands is one for all of these
        it = self._itself
        if control not in it._said:
            it._said[control] = of.values[tuple(which)]
        return it._said[control]

    def _at_rest(self, control) -> float:
        return control[1][0].rest[control[1][2]][control[1][3]] if control[0] == "holds" else super()._at_rest(control)

    def _by_order(self) -> dict:
        return {"when": When(self._itself)}

    def _of_hands(self, poses) -> list:
        """The values of what the hands of poses take, as controls. From here on a hand may have it."""
        takes = [holding(c[1][1].of) for p in poses for c in p if isinstance(c[1], tuple) and c[1][0] == "holds" and c[1][1] is not None]
        return [("holds", (of, *k)) for of in takes for k in of.values]

    def _puts(self, hand: str) -> bool:
        """Whether what has a thing is a hand of it, or what else brings that somewhere, and not a part that has it on (`Worn`)."""
        return True

    def _at_hand(self, hand: str) -> None:
        """A hand of it is to hold something: what tells where that is has to be there when the timeline is compiled."""

    def _foresees(self, plain: Mapping, start: Mapping, through) -> "Foresight":
        """How it stands at the seconds of an act of the poses `plain` from `start`. `through`: the ways through such poses."""
        raise NotImplementedError

    def _gripped(self, stands, hand: str, what, of: "Held", hand_at: tuple, there: tuple) -> list:
        """How a hand has a thing that it takes, as it `stands` and the thing lies `there`: the numbers `GRIP`."""
        raise NotImplementedError

    def _fits_there(self, plain: Mapping, hand: str, t: float, there: tuple, beside=None) -> bool:
        """Has a hand that takes a thing at a second close on it as that then is, moved so, `beside` the skin of the hand that has it; whether it is held in another way for it."""
        return False

    def _hand_there(self, hand: str, stands):
        """The skin of a hand as it `stands` then: triangles of the scene, or None where nobody goes round it."""
        return None

    def _brings(self, plain: Mapping, hand: str, of: "Held", grip: list, start: Mapping, after: float, until: float, lies=None, use=None, stands=None, slid=None) -> list | None:
        """Has the poses of `plain` after a second and until another say how the hand is held that has the thing, which `lies` there so (`IN`), and is in `use` (`USE`): what
        of that changes, `[(a pose's second, the ten numbers, how far it has gone in the hand then)]`, None for either that doesn't. `stands(t)`: how it stands at a pose, as `_foresees` has it. `slid`: how far the
        thing has gone in the hand, how far it goes once it is off what it lay on (`_settles`), and where in the scene it lay."""
        raise NotImplementedError

    def _settles(self, hand: str, taken: float, start: Mapping):
        """How far what a hand takes at a pose goes in it once it is off what it lay on, as `SLID` has it; None where it stays as it was taken. `taken`: that pose's second, less than 0 for what it has as the act begins."""
        return None

    def _takes_apart(self, keys) -> tuple:
        """What poses say, and apart from it when a hand takes a thing or lets go: `[(seconds, hand, the thing or None)]`."""
        plain, takes = {}, []
        for t, p in keys.items():
            says = plain[t] = dict(p._says)
            last = {}
            for k in [k for k in says if isinstance(k[1], tuple) and k[1][0] == "holds"]:
                if says.pop(k) > .5:
                    last[k[0]] = k[1][1]
            takes += [(float(t), hand, of) for hand, of in last.items()]
        return plain, sorted(takes, key=lambda e: (e[0], e[2] is not None))

    def _bare(self, keys: dict) -> dict:
        """The poses of an act without all that goes by who has what as it begins: what its hands take and let go of, and do with what they have. So it is
        known until it is played."""
        goes_by = lambda c: c[1] == "aims" or isinstance(c[1], tuple) and c[1][0] in self._BY_WHO_HAS  # noqa: E731
        if not any(goes_by(c) for p in keys.values() for c in p):
            return keys
        from .attached import comes_for

        for of in {c[1][1] for p in keys.values() for c in p if c[1][0] == "holds" and c[1][1] is not None}:
            comes_for(of.of)
        return {t: Pose({c: v for c, v in p.items() if not goes_by(c)}, p.of, p.figure) for t, p in keys.items()}

    def _means(self, keys, when: When, how: Mapping) -> None:
        """The script has come to the play of an act of the poses `keys`: from here on its hands may have what they take, and who gives it to them goes by
        when they do."""
        late, means = self._comes_late(how), {}
        for t, hand, what in self._takes_apart(keys)[1]:
            if what is not None:
                means.setdefault(holding(what.of), []).append((weakref.ref(self._itself), hand, late(hand, t)))
        for of, rows in means.items():
            of.meant[when] = rows

    def _comes_late(self, how: Mapping):
        """`late(hand, t)`: the second of an act at which a hand is where a pose of the second `t` has it, as far as that is known before it begins."""
        return lambda hand, t: t

    def _takes_from(self, keys, when: When, other: When) -> bool:
        """Whether an act of the poses `keys` takes a thing that a hand has or takes first in `other`, another of the same play."""
        for t, hand, what in self._takes_apart(keys)[1]:
            if what is None or (of := held(what.of)) is None:
                continue
            if any(other.seconds(u) < when.seconds(t) for _, _, u in of.meant.get(other, ())):
                return True
            if (n := of.who_now()) and of.hands[n - 1][0]() is other.figure() is not self._itself:
                return True
        return False

    def _by_others(self, of, when: When | None) -> list:
        """At which seconds of an act hands of others take a thing in the same play."""
        if when is None:
            return []
        return sorted(when.own(w.seconds(t)) for w, said in of.meant.items() if when.beside(w) for f, _, t in said if f() is not self._itself)

    def _given_away(self, takes: list, has: Mapping, when=None) -> list:
        """When each of its hands loses a thing to another hand, its own or another figure's in the same play: `[(hand, seconds)]`."""
        out, has = [], dict(has)
        rows = [(t, 1, hand, None if what is None else holding(what.of)) for t, hand, what in takes]
        for of in dict.fromkeys([*has.values(), *(of for *_, of in rows if of is not None)]):
            rows += [(t, 0, None, of) for t in self._by_others(of, when)]
        for t, _, hand, of in sorted(rows, key=lambda e: e[:2]):
            out += [(h, t) for h, o in has.items() if o is of and h != hand and of is not None]
            has = {h: o for h, o in has.items() if o is not of and h != hand} | ({hand: of} if hand is not None and of is not None else {})
        return out

    def _in_hands(self, values, when=None) -> dict:
        """What its hands hold, by the hand, as `values` has it, of a pose or of its trackers. Of an act that isn't played nobody knows that."""
        out, it = {}, self._itself
        if when is not None and when.play is None:
            return out
        for of in dict.fromkeys(c[1][0] for c in values if c[0] == "holds"):
            count = range(1, len(of.hands) + 1)
            took, n = max(((self._counted(of, n, TOOK, values, when), n) for n in count), default=(0.0, 0))
            if took > max((self._counted(of, n, LEFT, values, when) for n in count), default=0.0) and of.hands[n - 1][0]() is it:
                out[of.hands[n - 1][1]] = of
        return out

    def _counted(self, of, n: int, which: str, values, when=None) -> float:
        """The number of a hand's taking, as `values` have it for a hand of its own, and of another figure's as it is at this line, or was as an act began."""
        if of.hands[n - 1][0]() is self._itself:
            v = values.get(("holds", (of, n, which, 0)), of.values[n, which, 0])
            return float(now([current_value(v)], "a hand")[0]) if isinstance(v, ValueTracker) else float(v)
        kept = {} if when is None else when.others
        if (of, n, which) not in kept:
            kept[of, n, which] = float(now([current_value(of.values[n, which, 0])], "a hand")[0])
        return kept[of, n, which]

    def _on_it(self, says: Mapping, hand: str, of: "Held") -> set:
        """The points that a pose has a hand on which are this thing's."""
        raise NotImplementedError

    def _through_hands(self, plain, takes, start, through, late, when=None) -> dict:
        """The ways of what is known of the things that its hands take and let go in an act. `plain`, what the poses say by their seconds, comes to say
        how a hand that holds something is held on its way: as it took it, and so that the thing, not the hand, is at the place it goes to. `late(hand, t)`:
        the second at which a hand is where a pose of the second `t` has it. `when` it is played (`When`), None for a pose that is set."""
        it = self._itself
        has, steps, lies = self._in_hands(start, when), {}, {}
        self._taken_at = {}  # where each thing is as a hand takes it: `{(the hand, the pose's second): (the thing's `holding`, its place)}`
        value = lambda of, hand, which: [steps[c][-1][1] if (c := ("holds", (of, of.number(it, hand), which, i))) in steps else start.get(c, r) for i, r in enumerate(of.rest[which])]  # noqa: E731

        def step(t, of, hand, which, values):
            by = of.number(hand, NAME) if hand in of.carriers else of.number(it, hand)
            for i, v in enumerate(values):
                c = ("holds", (of, by, which, i))
                steps.setdefault(c, [(0.0, start.get(c, self._at_rest(c)))]).append((t, float(v)))

        def in_hand(row) -> tuple:
            """How a thing lies in a hand, by what `row` gives of that."""
            p, q = pose(row(IN))
            return tuple(a + b for a, b in zip(p, row(SLID))), q

        lies_in = lambda of, hand: in_hand(functools.partial(value, of, hand))  # noqa: E731
        between = lambda of, a, b: any(a < t <= b for t in self._by_others(of, when))  # noqa: E731  whether another takes it meanwhile

        def with_another(of, comes) -> tuple | None:
            """Where a thing is at a second that another figure has or had before that in the same play, and what gives the skin of that hand then."""
            plans = [] if when is None else [(when.own(w.seconds(t)), w, where) for w, rows in of.plans.items() if when.beside(w) for n, t, where in rows if of.hands[n - 1][0]() is not it]
            for _, w, where in sorted(plans, key=lambda e: -e[0]):
                if (got := where(s := w.own(when.seconds(comes)))) is not None:
                    return got, lambda: where.hand(s)
            return None

        again, put_back = {}, []  # what is attached to something again as a hand has put it back there, and how it lies to that
        known = {}  # since when this figure knows where a thing lies: as a hand of its own took it or put it down
        told, takes, theirs, since = takes, [], dict(has), {}  # a hand that is said again to hold what it has goes on holding it as it did
        for t, hand, what in told:
            of = None if what is None else holding(what.of)
            comes = late(hand, t)
            if of is not None and theirs.get(hand) is of and not between(of, since.get(hand, 0.0), comes):
                its = self._on_it(plain[t], hand, of)
                if any(plain[t][hand, ("on", g)] for g in its):  # it is on what it has in it already, wherever that is
                    plain[t] = {c: v for c, v in plain[t].items() if not (c[0] == hand and isinstance(c[1], tuple) and (c[1][0] == "by" or len(c[1]) > 1 and c[1][1] in its))}
                continue
            theirs = {h: o for h, o in theirs.items() if h != hand and o is not of} | ({} if of is None else {hand: of})
            since[hand] = comes
            takes.append((t, hand, what))
        for of in dict.fromkeys([*has.values(), *(holding(what.of) for _, _, what in takes if what is not None)]):
            of.takings[when] = {}
        for _, hand, what in takes:  # each is known to what it takes before anything is foreseen
            if what is not None:
                holding(what.of).number(it, hand)

        def on_its_way(hand, of, after, until):
            if not self._puts(hand):
                return
            until = min([until, *(t for t in self._by_others(of, when) if t > after)])  # by then another has it
            self._middle = np.array(value(of, hand, MID)[:3])
            goes = self._settles(hand, after, start)
            ahead.soon([late(hand, t) for t in sorted(plain) if after < t <= until], lies)
            slid = None if goes is None else (value(of, hand, SLID), goes, moved(pose(value(of, hand, AT)), tuple(self._middle.tolist())))
            for t, use, went in self._brings(plain, hand, of, value(of, hand, GRIP), start, after, until, value(of, hand, IN), value(of, hand, USE), lambda t: ahead.then(late(hand, t), lies), slid) or ():
                if use is not None:
                    step(late(hand, t), of, hand, USE, use)
                if went is not None:
                    step(late(hand, t), of, hand, SLID, went)

        def number_of(of, t) -> float:
            """A taking's number, which those after it are above: by the play and its seconds, and where nobody knows those yet one above all."""
            if when is not None and when.play is not None:
                return PLAY * when.play + min(max(when.seconds(t), 0.0), .99 * PLAY)
            return 1.0 + t + max((self._counted(of, n, which, start, when) for n in range(1, len(of.hands) + 1) for which in (TOOK, LEFT)), default=0.0)

        def next_of(hand, of, after):
            """The second at which a hand has the thing no more, for all that this figure does."""
            return min((t for t, h, what in takes if t > after and (h == hand or what is not None and held(what.of) is of)), default=math.inf)

        def lies_then(of, comes, stands) -> tuple | None:
            """How something that hands move is moved at a second of this act, as far as it is known by then; None where that is as it is at this line."""
            if (hand := next((h for h, o in has.items() if o is of), None)) is not None:
                return on(ahead.at(hand, stands), lies_in(of, hand))
            another = lambda: (with_another(of, comes) or (None,))[0]  # noqa: E731
            return lies.get(of) or (another() if when is None else when.asks(another))

        @contextlib.contextmanager
        def as_then(of, comes, stands):
            """While it is asked how things are, as if this one, and what it stands on or is attached to, were where they are at that second, in others' hands or by the
            edits beside this act. Gives what `ScriptState.meanwhile` does."""
            state, own = _script(), [c for c in of.carriers if (part := c.part()) is not None and part[0] is it]
            act = when.act() if when is not None and when.act is not None else None
            others = {c: c.part() for o in (of, *rides_on(of)) for c in o.carriers if (part := c.part()) is not None and part[0] is not it}
            beside = act._beside(comes) if others and act is not None else {}  # what other acts of the play have made of those by then
            for c, (figure, name) in others.items() if beside else ():
                p, q = limb_at(figure, name)
                c.foreseen = pose(now([*p, *q], "where a thing is attached", instead=beside).tolist())
            try:
                for _ in range(8 if own else 0):  # the body leans for a hand that comes to the head's hat, and the head with it, and so the hand goes elsewhere
                    was = [c.foreseen for c in own]
                    for c in own:
                        c.foreseen = ahead.at(c.part()[1], stands)
                    if None not in was and np.allclose([v for c in own for p in c.foreseen for v in p], [v for so in was for p in so for v in p], atol=1e-5):
                        break
                    stands = ahead.then(comes, lies)
                yield from _as_then(of, comes, stands, state)
            finally:
                for c in (*own, *others):
                    c.foreseen = None

        def _as_then(of, comes, stands, state):
            with moved_so({o: lie for o in rides_on(of) if (lie := lies_then(o, comes, stands)) is not None} if of.rides or of.carriers else {}):
                with state.meanwhile(when.seconds(comes), of.goes_by()) if state is not None and when is not None and when.play == state.plays else contextlib.nullcontext([]) as moves:
                    yield moves

        ahead = self._foresees(plain, start, through)
        for hand, of in has.items():
            on_its_way(hand, of, -1.0, next_of(hand, of, -1.0))
        had = [(-math.inf, of, hand) for hand, of in has.items()]  # and when each hand took what
        for t, hand, what in takes:
            comes = late(hand, t)
            stands = ahead.then(comes, lies)
            if (old := has.pop(hand, None)) is not None:
                if not between(old, known.get(old, -1.0), comes):  # nobody has it from this one
                    lies[old] = on(ahead.at(hand, stands), lies_in(old, hand))
                    step(comes, old, hand, AT, [*lies[old][0], *lies[old][1]])
                    step(comes, old, hand, LEFT, value(old, hand, TOOK))
                    if old.rides:
                        own = [value(old, hand, RIDE)[1 + 6 * j:4 + 6 * j] for j in range(len(old.rides))]
                        with as_then(old, comes, stands) as moves:
                            there = [p.tolist() for p in (now(place, "a place") for *_, place in old.rides)]
                            step(comes, old, hand, RIDE, [float(old.back_on(lies[old], own)), *(v for pair in zip(own, there) for p in pair for v in p)])
                            step(comes, old, hand, MID, [*value(old, hand, MID)[:3], float("unknown" not in moves and old.stands_still())])
                    if (was := old.attached_now()) is not None:  # from there it was taken
                        with as_then(old, comes, stands):
                            if was.takes_back(lies[old], old.middle()):
                                again[old] = back_to, *how = _taken_back(old, was, (it, hand), lies[old])
                                for which, row in {IN: how[1][0] + how[1][1], AT: (*lies[old][0], *lies[old][1]), GRIP: how[0], MID: (*old.middle(), 1.0), TOOK: [number_of(old, comes)]}.items():
                                    step(comes, old, back_to, which, row)
                                put_back.append((comes, old, *again[old]))
                    known[old] = comes
                step(comes, old, hand, TOOK, [0])
            if what is None:
                continue
            of = holding(what.of)
            n, number = of.number(it, hand), number_of(of, comes)
            of.takings[when].setdefault(n, []).append(number)
            other = next((h for h, o in has.items() if o is of), None)
            if between(of, known.get(of, -1.0), comes):  # another figure has or had it meanwhile
                if other is not None:
                    del has[other]
                other = None
                lies.pop(of, None)
            with as_then(of, comes, stands) as moves:
                stands = ahead.then(comes, lies) if of.rides or of.carriers or moves else stands
                if other is not None:  # out of its other hand
                    there = on(ahead.at(other, stands), lies_in(of, other))
                    self._fits_there(plain, hand, t, there, self._hand_there(other, stands))
                    stands = ahead.then(comes, {**lies, (of, hand): there})  # on it where the other hand has it
                    del has[other]
                else:
                    there, theirs = lies.get(of) if of not in again else _goes_so(*again[of]), None
                    if there is None and when is not None:  # another figure of this play has it by then
                        there = when.asks(lambda of=of, comes=comes: (with_another(of, comes) or (None,))[0])
                        if there is not None:
                            _, theirs = with_another(of, comes)
                            stands = ahead.then(comes, {**lies, (of, hand): there})
                    if there is None:
                        there = of.now()
                    elif self._fits_there(plain, hand, t, there, None if theirs is None else theirs()):
                        stands = ahead.then(comes, {**lies, (of, hand): there})
                hand_at = ahead.at(hand, stands)
                step(comes, of, hand, IN, [x for v in on(back(hand_at), there) for x in v])
                step(comes, of, hand, AT, [x for v in there for x in v])
                step(comes, of, hand, GRIP, self._gripped(stands, hand, what, of, hand_at, there))
                step(comes, of, hand, USE, REST[USE])
                if any(value(of, hand, SLID)):
                    step(comes, of, hand, SLID, REST[SLID])
                sure = "unknown" not in moves and of.stands_still()
                of.unsure = of.unsure or not sure
                step(comes, of, hand, MID, (*of.middle(), float(sure)))
                if of.rides:
                    step(comes, of, hand, RIDE, value(of, other, RIDE) if other is not None else [0.0, *(v for p in of.places_now() for v in p)])
            step(comes, of, hand, TOOK, [number])
            again.pop(of, None)
            lies[of], has[hand], known[of] = there, of, comes
            self._taken_at[hand, t] = of, there
            on_its_way(hand, of, t, next_of(hand, of, t))
            had.append((comes, of, hand))
        plans: dict = {}
        for comes, of, hand in had:  # for the act of another who takes it in the same play
            n = of.number(it, hand)

            def where(s, comes=comes, of=of, n=n, hand=hand):
                row = lambda which: [Steps(steps[c])(s) if (c := ("holds", (of, n, which, i))) in steps else start.get(c, r) for i, r in enumerate(of.rest[which])]  # noqa: E731
                if row(TOOK)[0] > 0:
                    return on(ahead.at(hand, ahead.then(s)), in_hand(row))
                return pose(row(AT)) if row(LEFT)[0] > 0 and s >= comes else None

            where.hand = lambda s, hand=hand: self._hand_there(hand, ahead.then(s))
            plans.setdefault(of, []).append((n, comes, where))
        for comes, of, *so in put_back:
            def where(s, comes=comes, of=of, so=so):
                if s < comes:
                    return None
                asked = (state := _script()) is not None and state.ahead is not None  # as of a later second already
                with contextlib.nullcontext() if asked else as_then(of, s, ahead.then(s)):
                    return _goes_so(*so)

            where.hand = lambda s: None
            of.takings[when].setdefault(n := of.number(so[0], NAME), []).append(number_of(of, comes))
            plans.setdefault(of, []).append((n, comes, where))
        for of, rows in plans.items():
            if when is not None:
                of.plans[when] = rows
        return {c: Steps(rows) for c, rows in steps.items()}


def _taken_back(of: Held, was, by: tuple, there: tuple) -> tuple:
    """What a thing is attached to again that a hand puts back `there`, where that takes it, and how it lies to that."""
    from .attached import own_box

    now_ = of.carrier(was.to, was.upright, by)
    at, lies = now_.takes(there, own_box(of))
    now_.far = was.far
    return now_, at, lies


def _goes_so(carrier, at: tuple, lies: tuple) -> tuple:
    """How a thing is moved that is attached so, at this line."""
    return on(carrier._limb_now(NAME, on=at), lies)


def _box(thing) -> tuple | None:
    """How wide and how high a thing is in the picture, as it is at this line of the script; None where that isn't known."""
    try:
        return tuple(float(v) for v in now([thing.get_width(), thing._picture_height()], "a size"))
    except (TypeError, ValueError, NotImplementedError):
        return None


def held(thing) -> Held | None:
    """What is known of a thing that some hand has or had, or of what it is a part of."""
    while _ANY[0] and thing is not None:
        if (got := thing.__dict__.get("_lent")) is not None:
            return got if isinstance(got, Held) else None  # what somebody shoves (`shoved`) lies in no hand
        thing = membership.owner_of(thing)
    return None


def _supports(place, thing) -> list:
    """The things of the scene by which a place goes, wherever they are: not what it is told by numbers that change, which are its author's."""
    out, own = {}, {id(h.node) for h in thing.get_family()}
    for e in X.leaves(*(v for v in place if isinstance(v, X.Expr))):
        t = e.owner if e.op == X.Op.Read else None
        if t is None or t.captured or t.channel not in ("world", "anchor_box", "points_box") or id(t.node) in own:
            continue
        if (h := getattr(t, "group", None) or getattr(t.node, "_palladion_owner", None)) is not None:
            out[id(h)] = h
    return list(out.values())


def limb_at(figure, hand: str, still=False) -> tuple:
    """Where a part of a figure is and how it is turned, to be read at this line of the script: a drawn joint goes by what was last said of it once that is settled."""
    if hasattr(figure, "_places"):
        figure._settle()
    return figure._limb_at(hand, still)


def _corners(thing) -> np.ndarray:
    return now([v for k in (-1.0, 1.0) for v in tuple(thing.get_critical_point((k, k, k)))[:3]], "how far a thing goes")


@contextlib.contextmanager
def moved_so(those: Mapping):
    """While it is asked how things are, as if these, `{what is known of a thing: how it is moved}`, were so already."""
    was = {of: of.foreseen for of in those}
    for of, how in those.items():
        of.foreseen = how
    try:
        yield
    finally:
        for of, how in was.items():
            of.foreseen = how


def of_point(point) -> Held | None:
    """What is known of the thing, some hand's now or then, that a point goes with."""
    return next(_gone_with(point), None) if _ANY[0] else None


def _gone_with(values):
    for e in X.leaves(*(v for v in values if isinstance(v, X.Expr))):
        t = e.owner if e.op == X.Op.Read else None
        if t is not None and t.channel != "property" and (h := getattr(t, "group", None) or getattr(t.node, "_palladion_owner", None)) is not None and (got := held(h)) is not None:
            yield got


def all_held() -> list[Held]:
    """All that hands have now or then, in the order in which the scripts came to it."""
    return sorted(_HELD, key=lambda h: h.nth)


def rides_on(of: Held, attached: bool = True) -> list[Held]:
    """The things that hands have now or then by which the own place of one goes, or that it is `attached` to: the tray that a cup stands on."""
    out, found = [of], [of]
    while found:
        thing = (last := found.pop()).thing()
        said = [e for h in thing.get_family() if h.node is not None for _, es in h.node.authored_exprs() for e in es]
        for other in (*_gone_with(said), *((o for c in last.carriers if c.part() is None and (o := held(c.to)) is not None) if attached else ())):
            if all(other is not o for o in out):
                out.append(other), found.append(other)
    return out[1:]


def figures_by(of: Held) -> set:
    """The figures by which a thing goes at some time: those that have it, or what it stands on, and of whose part it is attached to."""
    out = set()
    for one in (of, *rides_on(of)):
        for f, _ in one.hands:
            out |= {c.part()[0]} if (c := f()) in one.carriers and c.part() is not None else {c} if c is not None and c not in one.carriers else set()
    return out


def holding(thing) -> Held:
    """From here on a hand may have it."""
    thing = thing.__dict__.get("_real", thing)
    if (got := held(thing)) is not None:
        its = got.thing().thing if isinstance(got.thing(), Worn) else got.thing()
        if "_lent" in thing.__dict__ and its is not thing and got.hands:
            raise NotImplementedError(f"{thing!r} is in {got.thing()!r}, which a hand takes as a whole somewhere in the script: let hands take that, or never that and each of its members by itself")
        if "_lent" not in thing.__dict__ or its is thing:
            got._ride()
            return got
    if (one := thing.__dict__.get("_lent")) is not None and not isinstance(one, Held):
        raise NotImplementedError(f"{thing!r}: a part of a figure shoves it somewhere in the script, and a hand takes it: let only one of them move it")
    if (got := _worn(thing)) is not None:
        return got
    if membership.scene_affine(thing) is not None:
        a, b = membership.scene_affine(thing)
        if not (np.asarray(a).dtype != object and np.allclose(a, np.eye(3)) and not any(isinstance(v, X.Expr) or abs(v) > 1e-12 for v in b)):
            raise NotImplementedError(f"{thing!r} is a part of what is moved or turned as a whole, and a hand can't take it out of that: give the hand the whole, or add the part to the scene by itself")
    if (one := next((h for h in thing.get_family() if h is not thing and (of := h.__dict__.get("_lent")) is not None and of.hands), None)) is not None:
        raise NotImplementedError(f"{one!r} is in {thing!r}, and a hand takes it by itself somewhere in the script: let hands take each member by itself, or always {thing!r}")
    got = Held(thing)
    for h in thing.get_family():  # a plain group's members are read by themselves
        if membership.owner_of(h) is None or h is thing:
            for m in both(h):
                m.__dict__["_lent"] = got
            for n in both(h.node) if h.node is not None else ():
                setattr(n, "_lent", got)
    _ANY[0] = membership.HELD[0] = True
    from .attached import takes_over

    takes_over(got)
    return got


def worn(thing) -> None:
    """A limb is to go to a thing: if that is on a part of a figure, that part has it from here on as a hand would, so that where it is can be asked at every line."""
    thing = thing.__dict__.get("_real", thing)
    if hasattr(thing, "get_family") and held(thing) is None:
        _worn(thing)


def _worn(thing) -> Held | None:
    """What a part of a figure has on it (`Worn`), which a hand is to take."""
    members = [m for m in thing.get_family() if m.node is not None]
    members = [m for m in members if membership.owner_of(m) not in members]  # what others of it hold goes with those
    if len(on_ := {id(o): o for m in members for o in [membership.owner_of(m)]}) != 1 or not hasattr(part := next(iter(on_.values())), "_wears") or (by := part._wears()) is None:
        return None
    figure, hand, size = by
    _ANY[0] = membership.HELD[0] = True
    got = Held(worn := Worn(thing, size))
    for n in (n for m in members for n in both(m.node)):
        setattr(n, "_worn", got)
    worn._lent = worn.node._lent = got
    if thing.node is None:  # a plain group is asked for itself
        for m in both(thing):
            m.__dict__["_lent"] = got
    got.worn = worn
    n = got.number(figure, hand)
    got.values[n, TOOK, 0].node.value = (WORN, 0.0)  # before all that hands take
    got.takings["worn"] = {n: [WORN]}
    for i, v in enumerate(got.middle()):  # whoever reaches for it goes by where it is as that part stirs, however far it hangs from there
        got.values[n, MID, i].node.value = (float(v), 0.0)
    got.begins()
    part._wears(got)
    return got


def _go_along(compiler, of: Held, node) -> None:
    """Has the copies that a compile keeps off stage of what is held, for a change that takes no time (`timeline/mapped.py`), stand as that does in its
    group `node`: as it did at the change's line of the script, where that is known. The hand may be on the thing itself, so one of several changes of a
    frame that asked for the hand would ask for the next one."""
    from palladion.mobject.frame import matrix_quaternion

    stack = [compiler.core.root]
    while stack:
        n = stack.pop()
        for k, c in enumerate(n.children):
            if c is node:
                continue
            if vars(c).get("_lent") is of:
                n.children[k] = along = Group(type_name="HeldAsWas")
                along.parent, along.visible = n, False
                if (lies := _then(of, compiler.__dict__.get("_kept_for", {}).get(id(c)))) is None:
                    along.translation, along.rotation = (tuple(node.read(p, i) for i in range(k)) for p, k in (("translation", 3), ("rotation", 4)))
                else:
                    along.translation, along.rotation = tuple(lies[12:15]), matrix_quaternion(np.reshape(lies, (4, 4))[:3, :3].T)
                c.parent = along
                along.children[:] = [c]
                for clip in (clip for m in _all_in(c) for clip in m.clips()):
                    if (lies := _then(of, compiler.item_of.get(id(clip.interval)))) is not None:
                        _in_numbers(clip, node, lies)
            else:
                stack.append(c)
    # And a line's change of several drawings, or of several properties of one, goes by where the script has the hand, or the film had it a frame ago: each of them
    # would wait for the others, by which that goes.
    drawn = _all_in(node)[1:]
    for item, clips in _lines(compiler, of, drawn):
        for clip in clips if len(drawn) > 1 or len(clips) > 1 else ():
            _in_numbers(clip, node, lies if (lies := _then(of, item)) is not None else of.ago())


def _then(of: Held, item) -> list | None:
    """How a thing was moved as an animation begins, where the script knew that."""
    return None if item is None else np.eye(4).ravel().tolist() if id(item) in of.before else vars(item).get("_held_at", {}).get(id(of.node))


def _lines(compiler, of: Held, drawn: list) -> list:
    """The lines of the script, each a change that takes no time, that move what is held, each with those of its clips that go by where the hand is."""
    out = {}
    for clip in (clip for m in (*drawn, *_goes_by_numbers(drawn)) for clip in m.clips()):
        if (item := compiler.item_of.get(id(clip.interval))) is None or item.length != ("fixed", 0):
            continue
        clips = out.setdefault(id(item), (item, []))[1]
        if any(_of_hand(e, of.node) for v in _said(clip).values() for e in X.leaves(*(x for x in v if isinstance(x, X.Expr)))):
            clips.append(clip)
    return [*out.values()]


def lines(compiler) -> list:
    """Before the film's steps are written, which go by it: whether lines of the script move what hands have, and where the script couldn't say how a hand had it then.
    Gives the values by which what is held goes, of which nothing in the scene may tell before that lies in its hands (`place`)."""
    out = []
    for of in all_held() if _ANY[0] else ():
        if of.hands and (thing := of.thing()) is not None and (nodes := _nodes_of(thing)) and compiler.core.root in _above(nodes[0]):
            out.append(of.kept[WHO, 0].node)
            drawn = [m for n in nodes for m in _all_in(n)]
            them = _lines(compiler, of, drawn)
            of.lined = any(id(item) not in of.before for item, _ in them)
            if any(clips and _then(of, item) is None for item, clips in them):
                of.ago()
    return out


def _goes_by_numbers(nodes) -> list:
    """The numbers by which they go: what a change writes of one whose place goes by something else, beside that."""
    out, stack = {}, [*nodes]
    while stack:
        for _, es in stack.pop().authored_exprs():
            for n in (e.owner.node for e in X.leaves(*es) if e.op == X.Op.Read):
                if isinstance(n, Tracker) and id(n) not in out and n.__dict__.get("_stepped") is None:
                    out[id(n)] = n
                    stack.append(n)
    return [*out.values()]


def _said(clip) -> dict:
    return {name: v for name in ("start", "end", "expr") if isinstance(v := getattr(clip, name), tuple)}


def _of_hand(e, node) -> bool:
    """Whether it reads where a hand's group `node` is as a clip starts."""
    return e.op == X.Op.Read and (t := e.owner).captured and t.node is node and t.channel == "world" and t.frame is None


def _in_numbers(clip, node, lies) -> None:
    """Has a clip that goes by where a hand's group `node` is as it starts go by the numbers of that."""
    for name, v in _said(clip).items():
        if any(isinstance(e, X.Expr) for e in v):
            setattr(clip, name, X.replace_leaves(v, lambda e: lies[e.owner.component] if _of_hand(e, node) else None))


def _all_in(node) -> list:
    return [node, *(m for c in node.children for m in _all_in(c))]


def _above(node) -> list:
    return [] if node.parent is None else [node.parent, *_above(node.parent)]


def _nodes_of(thing) -> list:
    """The nodes that a hand has when it has a thing, each under what isn't of it, with those by which it went along with another before (`timeline.carried`)."""
    from palladion.mobject.handle import family_nodes

    nodes = [n for n in family_nodes([thing], "holds") if not isinstance(n, Tracker)]
    ids = set(map(id, nodes))
    return [_with_its_way(n) for n in nodes if n.parent is not None and id(n.parent) not in ids]


def _with_its_way(node):
    while hasattr(node.parent, membership.CARRIER):
        node = node.parent
    return node


def place(compiler) -> None:
    """Puts what is held into the groups that go with the hands, for one compile (`timeline/compile.py`)."""
    if not _ANY[0]:
        return
    placed = []
    for h in {id(h): h for h in compiler.__dict__.get("_reached") or compiler._declaring_handles()}.values():
        worn = None if h.node is None or (of := h.node.__dict__.get("_worn")) is None else of.worn
        of = (h if worn is None else worn).__dict__.get("_lent")
        if of is None or not of.hands or of.thing() is not (h if worn is None else worn):
            continue
        if worn is not None and any(of is o for o, _ in placed):  # with another of its members
            continue
        nodes = _nodes_of(h if worn is None else worn.thing)
        ids = set(map(id, nodes))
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
        if worn is not None:  # out of that part, and as large as it was there
            parent.children[:] = rest
            for n in nodes:
                n.parent = worn.node
            worn.node.children[:], worn.node.parent = nodes, node
            compiler.core.enroll(worn.node)
            node.children[:] = [worn.node]
            below = of.hands[0][0]()._itself.node
            parent = below.parent
            rest = list(parent.children)
            first = rest.index(below) + 1
        node.parent = parent
        parent.children[:] = [*rest[:first], node, *rest[first:]]
        _go_along(compiler, of, node)
        placed.append((of, node))
    if placed and "palladion.rig.hands" in sys.modules:
        from . import between

        for of, node in placed:
            if isinstance(of, Held):
                between.place(of, node, compiler.core)
