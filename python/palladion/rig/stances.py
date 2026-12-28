"""A figure drawn in several stances: standing and seated, from the side and from before.

**A stance is one way in which the figure was drawn** (`Stance`): where its joints and marks are on that paper. What is drawn in it is bent
from there by the same joints as all else, so in any pose the joints of all drawings are in one place, and in its own stance each is as it was drawn.

**How far the figure is on the way from one to another** (`Between`) is one number, told by the bones that are not alike in the two, each by how
unlike it is there. Only neighbours are on a way: a third one that lies between two parts them.

**On that way the two drawings are one shape** (`going_over`): each goes to where the other has the same places (`passing`), by as much of the way as the figure has gone, so
whichever is seen, the shape is the same. **Which one is seen** (`Chooser`) changes past the point up to which they are good, on the side to which
the figure goes, and not back before it is as far past that the other way; there the paint of the one comes on over the other's.

None of it says anything of the joints, which never read it."""

from __future__ import annotations

import math
from dataclasses import dataclass, field, replace
from functools import reduce
from typing import Callable, Iterable, Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from .reads import Pair, held, write
from .skeleton import Placed, Skeleton, _near

#: Up to which share of the way to a neighbour a drawing is good, where nothing is said.
GOOD = .5
#: How far past that the figure goes before the other is shown, as a share of the way.
PAST = .06
#: How much a turn by one radian counts against bones that are elsewhere, as a share of how large the figure is.
AROUND = .35
#: How long the paint of the one takes at the most to go over into the other's, in seconds, and what share of that the upper one takes to come.
LASTS, COMES = .25, .65
#: In what share of the way, gone through past the change, it is over sooner: at once in a fast move.
SOON = .2


@dataclass(frozen=True)
class Stance:
    """`rest`: where each joint and mark of the figure is in the drawings of this stance; `turn`: how far what hangs from each joint is turned there
    from how the figure's own drawing has it; `off`: how far a mark is out of its place on what carries it; `told`: the joints and marks whose places were said, the others being where these carry them; `by`: which
    of them say how near the figure is to it; `good`: up to which share of the way to the next its drawings are good; `ends`: the joints at the end of a limb, or a head, whose turn was said, which no bone shows; `alone`: `off` but for how far the body has a mark on it there, going with its limbs (`trunk`). Of one from another side
    (`views.Views`), `view`: how the figure is turned there, `flat`: where its joints are in the plane in which it is posed, and `out`: how far out of where they are seen the drawing has them."""

    name: object
    rest: Mapping[str, tuple[float, float]]
    turn: Mapping[str, float] = field(default_factory=dict)
    told: frozenset = frozenset()
    by: tuple[str, ...] | None = None
    good: float | None = None
    off: Mapping[str, tuple[float, float]] = field(default_factory=dict)
    view: float | None = None
    flat: Mapping[str, tuple[float, float]] | None = None
    out: Mapping[str, tuple[float, float]] = field(default_factory=dict)
    ends: frozenset = frozenset()
    alone: Mapping[str, tuple[float, float]] = field(default_factory=dict)

    @property
    def stands(self) -> Mapping[str, tuple[float, float]]:
        """Where the joints are in the plane in which the figure is posed."""
        return self.rest if self.flat is None else self.flat


def _carried(at, on: Mapping[str, float], places: Mapping, turn: Mapping, s: Skeleton, marks: Mapping, off=(0.0, 0.0)) -> tuple:
    """Where what a mark is on has it, `off` out of its place there, and the cosine and the sine by which that is turned."""
    x = y = cos = sin = 0.0
    for n, share in on.items():
        home, (px, py) = s.rest.get(n) or marks[n][0], places[n]
        c, k = math.cos(turn.get(n, 0.0)), math.sin(turn.get(n, 0.0))
        dx, dy = at[0] - home[0] + off[0], at[1] - home[1] + off[1]
        x, y = x + share * (px + c * dx - k * dy), y + share * (py + k * dx + c * dy)
        cos, sin = cos + share * c, sin + share * k
    return (x, y), (cos, sin)


def stance(name, s: Skeleton, said: Mapping[str, Sequence[float]], marks: Mapping[str, tuple], by=None, good=None, legs: Sequence[tuple[str, str, str]] = (),
           posed: Mapping[str, Placed] | None = None, turned_to: Iterable[str] = ()) -> Stance:
    """`said`: the places that a drawing shows; `marks`: of each of the figure's marks its place at rest and what it is on, with shares; `legs`: the hip, the knee and
    the ankle of each. A foot lies flat where nothing that hangs from it says otherwise, over its toes where these alone are told, and a knee that isn't told is where a leg of these bones has it. A head stays level.
    `posed`: how all of the figure stands in the pose that the drawings were made for; then `said` has the joints that are elsewhere than there, and the rest is as it stands;
    `turned_to`: the joints whose turn that pose says."""
    if odd := next((n for n in said if n not in s.rest and n not in marks), None):
        raise ValueError(f"drawn({name!r}): {odd!r} is no joint and no mark of the figure: {_near(odd, (*s.rest, *marks))}")
    told = {n: (float(p[0]), float(p[1])) for n, p in said.items()}
    if len(told) < 2 and posed is None:
        raise ValueError(f"drawn({name!r}): it takes the places of two joints at least to say how the figure stands in it")
    kids = {j: [n for n in s.order if s.parent[n] == j] for j in s.order}
    limbs, flat, hips = s.limbs(), {leg[2] for leg in legs}, {leg[0]: leg for leg in legs}
    for _, _, foot in legs:
        if foot not in told and (toe := next((n for n in kids[foot] if n in told), None)) is not None:
            told[foot] = tuple(np.subtract(told[toe], s.bone(toe)).tolist())
    rest: dict = {}
    turn: dict[str, float] = {}

    def turned(j: str, at) -> float | None:
        """How far the bones that hang from a joint are turned, by those of them whose ends are told: the back's before a limb's."""
        found = [(n in limbs and j not in limbs, _angle(s.bone(n), np.subtract(told[n], at))) for n in kids[j] if n in told and s.bone(n) != (0, 0)]
        return min(found, key=lambda f: f[0])[1] if found else None

    root, stands = s.root, frozenset(told) if posed is None else frozenset(told) | _moved(s, posed)
    if posed is not None:
        rest[root] = told.get(root, tuple(posed[root][:2]))
    elif root not in told:  # it stands where the nearest that is told has it, turned as that
        n = min(told, key=lambda n: math.dist(s.rest.get(n) or marks[n][0], s.rest[root]))
        told_at = s.rest.get(n) or marks[n][0]
        rest[root] = tuple(np.add(told[n], np.subtract(s.rest[root], told_at)).tolist())
    for j in s.order:
        p = s.parent[j]
        if j in told:
            rest[j] = told[j]
        elif p is not None:
            # As it hangs from what carries it: in the pose, or in the figure's own drawing.
            a, (x, y) = (turn[p], s.bone(j)) if posed is None else (turn[p] - posed[p].turn, np.subtract(posed[j][:2], posed[p][:2]).tolist())
            c, k = math.cos(a), math.sin(a)
            rest[j] = rest[p][0] + c * x - k * y, rest[p][1] + k * x + c * y
        if (leg := hips.get(j)) is not None and leg[1] not in told and leg[2] in told:
            told[leg[1]] = _knee(s, leg, rest[j], told[leg[2]])
        own = turned(j, rest[j])
        if own is None and posed is not None:
            own = posed[j].turn + (0.0 if p is None else turn[p] - posed[p].turn)
        if own is None and p is not None and j not in flat and j != "head":  # nothing that hangs from it says so: as the bone to it
            own = _angle(s.bone(j), np.subtract(rest[j], rest[p])) if j in told and s.bone(j) != (0, 0) and not kids[j] else turn[p]
        turn[j] = 0.0 if own is None else own
    off = {}
    for m, (at, on) in marks.items():
        (x, y), (c, k) = _carried(at, on, rest, turn, s, marks)
        rest[m] = told.get(m, (x, y))
        turn[m] = sum(share * turn.get(n, 0.0) for n, share in on.items())
        if m in told:  # out of the place where what it is on has it, told in that
            dx, dy, size = told[m][0] - x, told[m][1] - y, c * c + k * k
            off[m] = (c * dx + k * dy) / size, (c * dy - k * dx) / size
    by = (by,) if isinstance(by, str) else None if by is None else tuple(by)
    if odd := next((n for n in by or () if n not in s.rest), None):
        raise ValueError(f"drawn({name!r}, made_for=...): {odd!r} is no joint of the figure: {_near(odd, s.rest)}")
    return Stance(name, rest, turn, stands | frozenset(told), by, good, off, ends=frozenset(j for j in turned_to if not any(s.bone(n) != (0, 0) for n in kids[j])))


def _moved(s: Skeleton, posed: Mapping[str, Placed]) -> frozenset:
    """The joints that a pose has elsewhere, and what carries them: these say how near a figure is to it."""
    away = {j for j, p in posed.items() if math.dist(p[:2], s.rest[j]) > 1e-9}
    return frozenset(away | {s.parent[j] for j in away if s.parent[j] is not None} | {j for j, p in posed.items() if abs(p.turn) > 1e-9 and (s.parent[j] is None or abs(p.turn - posed[s.parent[j]].turn) > 1e-9)})


def _knee(s: Skeleton, leg: tuple[str, str, str], hip, foot) -> tuple[float, float]:
    """Where a leg has its knee between these two places, on the side on which it bends."""
    a, b = (math.hypot(*s.bone(j)) for j in leg[1:])
    way = np.subtract(foot, hip)
    far = max(float(np.hypot(*way)), 1e-9)
    ux, uy = way / far
    along = min(max((a * a - b * b + far * far) / (2 * far), -a), a) if far < a + b else a * far / (a + b)
    out = math.sqrt(max(a * a - along * along, 0.0)) if far < a + b else 0.0
    out *= math.copysign(1.0, s.bends(leg[2]) or s.drawn_side(leg[2]))
    return hip[0] + along * ux - out * uy, hip[1] + along * uy + out * ux


def own_stance(s: Skeleton, marks: Mapping[str, tuple]) -> Stance:
    """How the figure stands in the drawing it was made of."""
    return Stance(None, {**s.rest, **{m: at for m, (at, _) in marks.items()}}, {**dict.fromkeys(s.rest, 0.0), **dict.fromkeys(marks, 0.0)})


def _angle(a, b) -> float:
    return math.atan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1])


def of_stance(s: Skeleton, st: Stance) -> Skeleton:
    """The skeleton as if the figure had been drawn so."""
    import copy

    out = copy.copy(s)
    out.rest = {j: st.rest[j] for j in s.rest}
    return out


def pose_of(s: Skeleton, st: Stance) -> dict:
    """The controls that have the figure stand so, but for its feet (`Rig.pose`): what it says of joints whose places the stance tells, and of what carries them."""
    out, up = {}, lambda j: s.side.get(j, 1)
    says = {a for j in st.told if j in s.rest for a in _up(s, j)}
    for j in s.order:
        if j not in says:
            continue
        p = s.parent[j]
        if p is None:
            x, y = np.subtract(st.rest[j], s.rest[j])
            out |= {(j, "x"): float(x), (j, "y"): float(y)}
            base = 0.0
        else:
            bone, now = s.bone(j), np.subtract(st.rest[j], st.rest[p])
            if bone == (0, 0):
                continue
            base = _angle(bone, now)
            out[j, "swing"] = up(j) * _round(base - st.turn[p])
            out[j, "stretch"] = float(np.hypot(*now) / math.hypot(*bone))
        out[j, "turn"] = up(j) * _round(st.turn[j] - base)
    return {c: (1.0 if c[1] == "stretch" else 0.0) if abs(v - (c[1] == "stretch")) < 1e-9 else v for c, v in out.items()}


def _round(a: float) -> float:
    return (a + math.pi) % (2 * math.pi) - math.pi


def _up(s: Skeleton, j: str) -> Iterable[str]:
    while j is not None:
        yield j
        j = s.parent[j]


def halfway(s: Skeleton, a: Stance, b: Stance, marks: Mapping[str, tuple], share: float = .5) -> tuple[dict[str, tuple[float, float]], dict[str, float]]:
    """Where the joints and marks are on the way from one stance to another, and how far what hangs from them is turned: the bones turned, and as long, by so much."""
    out: dict = {}
    turn: dict[str, float] = {}
    a, b = (replace(st, rest=st.stands) for st in (a, b))
    for j in s.order:
        p = s.parent[j]
        turn[j] = a.turn[j] + share * _round(b.turn[j] - a.turn[j])
        if p is None:
            out[j] = tuple((1 - share) * u + share * v for u, v in zip(a.rest[j], b.rest[j]))
            continue
        u, v = (np.subtract(st.rest[j], st.rest[p]) for st in (a, b))
        long = (1 - share) * np.hypot(*u) + share * np.hypot(*v)
        lu, lv = np.hypot(*u), np.hypot(*v)
        way = math.atan2(*(u if lu else v)[::-1]) + share * (_angle(u, v) if lu and lv else 0.0)
        out[j] = out[p][0] + long * math.cos(way), out[p][1] + long * math.sin(way)
    for m, (at, on) in marks.items():
        off = tuple((1 - share) * u + share * v for u, v in zip(a.off.get(m, (0.0, 0.0)), b.off.get(m, (0.0, 0.0))))
        out[m], _ = _carried(at, on, out, turn, s, marks, off)
    return out, turn


def _turned(v, a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([c * v[0] - s * v[1], s * v[0] + c * v[1]])


class Between:
    """How far a figure is on the way from the stance `a` (0) to `b` (1): of each bone that differs, `bones[(from, to)]`, how much a unit of it aside and up tells,
    as what carries the whole figure is turned; of each end of a limb whose turn was said and differs, `turns[joint]`, how much a radian tells; and `less`, what they come to at `a`."""

    def __init__(self, s: Skeleton, a: Stance, b: Stance, loose: Iterable[str] = (), views: tuple[float, float] = (0.0, 0.0)):
        self.root, self.bones, self.turns, self.less = s.root, {}, {}, 0.0
        both = [st for st in (a, b) if st.name is not None]
        by = None if all(st.by is None for st in both) else {n for st in both for n in st.by or st.told}
        told = frozenset.intersection(*(st.told for st in both))
        whole = 0.0
        self.alternatives = False  # whether both say where the same joint is: a sleeve drawn for a bent left arm and one for the right are none
        for j in s.order:
            p = next((a for a in list(_up(s, j))[1:] if a in told), s.root)  # a hip that isn't told leaves the knee to be told from the back
            if j == s.root or j not in told or j in loose or by is not None and not {j, p} & by:
                continue
            self.alternatives = True
            u, v = (_turned(np.subtract(st.stands[j], st.stands[p]), -st.turn[s.root]) for st in (a, b))
            d = v - u
            if np.hypot(*d) > .02 * max(np.hypot(*u), np.hypot(*v)):
                self.bones[p, j] = d
                whole += float(d @ d)
                self.less += float(d @ u)
            if j in a.ends | b.ends:  # a hand, a head: what lies on it goes as far as if it were as long as the bone that carries it
                long, first, second = math.hypot(*s.bone(j)), *(st.turn[j] - st.turn[s.root] for st in (a, b))
                if abs(second - first) > 1e-9:
                    self.turns[j] = long * long * (second - first)
                    whole, self.less = whole + self.turns[j] * (second - first), self.less + self.turns[j] * first
        # A turn counts as well, by as much as a figure is wide that is as tall.
        first, second = (v * AROUND * float(np.ptp(list(s.rest.values()), axis=0).max()) for v in views)
        self.view = 0.0
        if abs(second - first) > 1e-9:
            whole, self.less = whole + (second - first) ** 2, self.less + (second - first) * first
            self.view, self.alternatives = (second - first) * (second - first) / (views[1] - views[0]), True
        self.alike = not whole > 0
        if not self.alike:
            self.bones, self.turns = ({k: d / whole for k, d in each.items()} for each in (self.bones, self.turns))
            self.less, self.view = self.less / whole, self.view / whole

    def told(self, places: Mapping[str, tuple], turned: Callable[[str], object], view=0.0, m=X):
        """The share, 0 to 1, where the joints are at `places`, what hangs from the joint `j` is `turned(j)` in their plane, and the figure is turned to `view`."""
        along = across = 0.0
        for (p, j), (dx, dy) in self.bones.items():
            x, y = places[j][0] - places[p][0], places[j][1] - places[p][1]
            along, across = along + float(dx) * x + float(dy) * y, across + float(dx) * y - float(dy) * x
        turn = turned(self.root)
        v = m.cos(turn) * along + m.sin(turn) * across
        for j, much in self.turns.items():
            v = v + much * (turned(j) - turn)
        v = v + self.view * view - self.less
        return np.clip(v, 0.0, 1.0) if m is np else X.clip(v, 0.0, 1.0)


def _features(s: Skeleton, st: Stance, bones: Sequence[tuple], view: float, ends: Sequence[str] = ()) -> np.ndarray:
    size = float(np.ptp(list(s.rest.values()), axis=0).max())
    return np.concatenate([*(_turned(np.subtract(st.stands[j], st.stands[p]), -st.turn[s.root]) for p, j in bones),
                           [math.hypot(*s.bone(j)) * (st.turn[j] - st.turn[s.root]) for j in ends], [view * AROUND * size]])


def neighbours(s: Skeleton, stances: Sequence[Stance], views: Sequence[float] | None = None) -> list[tuple[int, int]]:
    """Which of several stances go over into one another: two that have no third between them, nearer to the middle of their way than they are."""
    shown = [j for j in s.order if s.parent[j] is not None and any(j in st.told for st in stances)]
    ends = [j for j in shown if any(j in st.ends for st in stances)]
    f = np.array([_features(s, st, [(s.parent[j], j) for j in shown], view, ends) for st, view in zip(stances, views or [0.0] * len(stances))])
    out = []
    for i in range(len(stances)):
        for k in range(i + 1, len(stances)):
            middle, half = (f[i] + f[k]) / 2, np.linalg.norm(f[i] - f[k]) / 2
            if all(np.linalg.norm(f[n] - middle) >= .98 * half for n in range(len(stances)) if n not in (i, k)):
                out.append((i, k))
    return out


def eased(share, m=X):
    """How much of the way the shapes have gone where the figure has gone so far."""
    return share * share * (3 - 2 * share)


def composed(own: Sequence, words: Sequence[Sequence]) -> list:
    """How much of each of several drawings there is: `own`, as follows from how the figure stands, and over it one word after the other, the figure's and then the part's, each of which has what
    it says and leaves the rest to what is under it. None is ever less than nothing and together they are 1, however far an act swings past a pose."""
    out = list(own)
    for word in words:
        much = [X.clip(w, 0.0, 1.0) if isinstance(w, X.Expr) else min(max(w, 0.0), 1.0) for w in word]
        if not any(isinstance(w, X.Expr) or w for w in much):
            continue
        whole = sum(much, 0.0)
        left, over = X.maximum(1.0 - whole, 0.0), X.maximum(whole, 1.0)
        out = [left * v + w / over for v, w in zip(out, much)]
    return out


class Chooser:
    """Which of its stances a part of a figure shows that has a drawing for each of these (`names`, None the figure's own), and how much of each there is in how it stands.

    A stance's part (`parts`) is how near the figure is to it on the ways to its neighbours, on that on which it is farthest from it, and what poses say of it over that (`composed`); all of
    them together are 1. **The shapes, the choice and the going over all go by these.** A drawing goes toward each of its neighbours' by their parts, so all of them are of one shape wherever
    the figure stands. The paint goes over from one to another only where the two were laid on each other and found to be the same (`proven`); any other change is at once.

    `beside`: the stances needn't be alternatives, as those that marks go by: a figure may be in two that speak of other joints, and is then wholly in both."""

    def __init__(self, rig, names: tuple, beside: bool = False):
        self.names, s = names, rig.skeleton
        self.stances = [rig._stance(n) for n in names]
        views = [0.0 if rig._views is None else rig._views.of(st) for st in self.stances]
        n, between = len(names), lambda i, k: Between(s, self.stances[i], self.stances[k], rig._loose, (views[i], views[k]))
        self.between = {(i, k): between(i, k) for i, k in neighbours(s, self.stances, views)}
        #: With which others each of them shares the figure: those that say where the same joints are. Of these, with it, there is one whole.
        self.among = [[k for k in range(n) if k != i and (not beside or between(*sorted((i, k))).alternatives)] for i in range(n)]
        for (i, k), b in list(self.between.items()):
            if b.alike and not beside:
                one, other = (repr(self.names[j]) if self.names[j] is not None else "the figure's own drawing" for j in (i, k))
                raise ValueError(f"the figure stands alike in {one} and {other}: say in `drawn(...)` where the joints are that are elsewhere there")
            if b.alike or k not in self.among[i]:
                del self.between[i, k]
        self.pairs = list(self.between)
        self.proven: dict[tuple[int, int], float] = {}  # of which two the paint of the one may go over into the other's, and in how much of the time that takes at the most
        pair = lambda x=0.0, y=0.0: rig._own(Pair(x, y))  # noqa: E731
        self.parts = [pair(float(i == 0), float(i == 0)) for i in range(n)]  # of each, as the figure stands, and as the shapes go
        self.shown, self.comes, self.over = pair(), pair(), pair(0.0, 1.0)  # which is seen; which as the film begins; which before it, and how far the one has gone over into the other

    @property
    def values(self) -> tuple:
        """The figure's values that are this one's."""
        return *self.parts, self.shown, self.comes, self.over

    def much(self, i: int, k: int):
        """How much of the way to the stance `k` a drawing of `i` goes, 0 to 1."""
        return self.share_of(k)

    def share_of(self, i: int):
        """How much of a stance there is in how the figure stands: 1 in it, and with those of its neighbours 1 on the way to them."""
        return self.parts[i].node.read("value", 1)

    def changes_at(self, i: int, k: int) -> float:
        """The share of the way from `i` to `k` at which the one takes the place of the other."""
        a, b = self.stances[i].good, self.stances[k].good
        if a is None and b is None:
            return GOOD
        if a is not None and b is not None:
            return a / (a + b)
        return a if a is not None else 1 - b

    def write(self, rig, words: Sequence[Mapping[object, object]] = (), view=None) -> None:
        """Its values follow the figure. `words`: how much its poses say of each stance, by name, the last of them over those before; `view`: to where what it is of is turned, where that isn't as
        the whole figure is."""
        places, turned, whole = rig._stands_now()
        view = whole if view is None else view
        n, words = len(self.names), [[word.get(name, 0.0) for name in self.names] for word in words]
        far = {p: b.told(places, turned, view) for p, b in self.between.items()}

        def account(these: tuple, way) -> dict:
            """Of each of these stances, which are each other's alternatives, its part, where `way(u)` is how far the figure is said to be on the ways."""
            on = dict.fromkeys(these, 1.0)
            for (i, k), u in far.items():
                if i in on and k in on:
                    u = way(u)
                    on[i], on[k] = X.minimum(on[i], 1.0 - u), X.minimum(on[k], u)
            if len(on) > 2:  # Of two that don't go over into one another only the nearer counts, so that all that do count know the way to each other; on the way between two they are 1 together.
                others = {i: [k for k in self.among[i] if k in on] for i in on}
                # By a trace each counts all the same, so that of two that are as near there is half of each.
                on = {i: X.maximum(v - reduce(X.maximum, [on[k] for k in others[i] if not {(i, k), (k, i)} & self.between.keys()], 0.0), 0.0) + 1e-6 * v for i, v in on.items()}
                whole = {i: sum((w for k, w in on.items() if k == i or k in others[i]), 0.0) for i in on}
                on = {i: X.where(whole[i] > 1e-9, v / X.maximum(whole[i], 1e-9), float(i == 0)) for i, v in on.items()}
            return on

        def parts(way) -> list:
            """Of each stance its part. What speaks of the one arm alone shares the figure with none that speaks of the other, and there is as much of its own drawing for the one as if the other weren't there."""
            groups = [tuple(sorted((i, *self.among[i]))) for i in range(n)]
            accounts = {these: account(these, way) for these in dict.fromkeys(groups)}
            return composed([accounts[these][i] for i, these in enumerate(groups)], words)

        for v, raw, shape in zip(self.parts, parts(lambda u: u), parts(eased)):
            write(v.node, "value", (fold(X.lift(raw)), fold(X.lift(shape))))
        near = [v.node.read("value", 0) for v in self.parts]
        shown, over = self.shown.node, self.over.node
        past = lambda i, k: near[k] / X.maximum(near[i] + near[k], 1e-6) - self.changes_at(i, k)  # how far beyond the change from the one to the other  # noqa: E731

        # The one that stands against all the others: of each, how far it is past the change to the one that has the most on it, and that for which this is least. Two that are said to be good for
        # different shares may each be better than the next of three, round and round, so it is one choice among all, and no pair is asked alone.
        short = [reduce(X.maximum, [past(i, k) for k in range(n) if k != i]) for i in range(n)]
        best, least = X.lift(0.0), short[0]
        for i, v in enumerate(short[1:], 1):
            less = v < least
            best, least = X.where(less, float(i), best), X.where(less, v, least)

        def after(before):
            """Which is seen next, where that one was: the best, once it is past the change by so much that a figure that hovers there doesn't have it go to and fro."""
            out = before
            for i in range(n):
                to = X.lift(float(i))
                for k in range(n):
                    if k != i:
                        holds = PAST * min(1.0, 2 * (1 - self.changes_at(i, k)))
                        to = X.where(X.eq(best, float(k)) & (past(i, k) > holds) & (short[i] - least > holds), float(k), to)
                out = X.where(X.eq(before, float(i)), to, out)
            return out

        # The film begins with the one that would be seen if the figure had come to stand so from anywhere.
        write(self.comes.node, "value", (fold(best), 0.0))

        def was(value) -> tuple:
            """What was seen, of a value of `shown`: before the film's first step what it comes to."""
            return X.where(value[1] > .5, value[0], self.comes.node.read("value", 0))

        def goes_over(own, dt: float) -> tuple:
            begun, seen = shown.read("value", 1) > .5, was([shown.read("value", i) for i in (0, 1)])
            other, came, now_on = own[0], X.where(begun, own[1], 1.0), after(seen)
            changes = X.where(X.eq(now_on, seen), 0.0, 1.0) > .5
            # Turned back on the way, it goes back from where it is.
            on, other = X.where(changes, X.where(X.eq(now_on, other), 1.0 - came, 0.0), came), X.where(changes, seen, other)
            gone, lasts = X.lift(1.0), X.lift(1.0)
            for (i, k), much in self.proven.items():  # through well past the change it is over sooner
                for a, b in ((i, k), (k, i)):
                    these = X.eq(now_on, float(b)) & X.eq(other, float(a))
                    gone, lasts = X.where(these, X.clip((past(a, b) - PAST) / SOON, 0.0, 1.0), gone), X.where(these, much, lasts)
            on = X.minimum(X.maximum(on + dt / (LASTS * lasts), gone), 1.0)
            return other, on

        shown._stepped = over._stepped = Stepped(lambda dt: [(over, lambda s: goes_over(s.value, dt)), (shown, lambda s: (after(was(s.value)), 1.0))], hold=True)

    def there(self, i: int) -> tuple:
        """Whether a drawing of the stance `i` is there, and how much of it is."""
        shown = held(self.shown, self.comes)
        came = X.where(self.shown.node.read("value", 1) > .5, self.over.node.read("value", 1), 1.0)
        before = self.over.node.read("value", 0)
        is_, was = X.eq(shown, float(i)), X.eq(before, float(i)) & (came < 1.0)
        # The one that lies above comes on over the other, and only then does that go: nothing is ever seen through.
        above = lambda other: float(i) > other  # noqa: E731
        ease = lambda come, up: X.where(up, X.smoothstep(come, over=(0.0, COMES)), X.smoothstep(come, over=(0.0, 1.0 - COMES)))  # noqa: E731
        much = X.where(is_, X.where(came < 1.0, ease(came, above(before)), 1.0), X.where(was, ease(1.0 - came, above(shown)), 0.0))
        return much > 0.0, much


__all__ = ["Between", "Chooser", "composed", "Stance", "eased", "halfway", "neighbours", "of_stance", "own_stance", "pose_of", "stance"]
