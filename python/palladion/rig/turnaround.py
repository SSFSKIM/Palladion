"""`P.Head`: a head drawn from several sides, front, three-quarter, side and back, that turns all the way and acts as one face.

**Each view is shown where it is the nearest, and turns by what is left.** A drawing on its form (`form`) is good for some 25 degrees either
way, so between two views both stand at the same angle where they change, from one frame to the next, as in drawn animation. Which one it is
follows from the turn alone.

**All is decided once** (`head.Acting._decide`), how the head is turned, what it looks at, where its lids are, and handed to each view, which
lays it out on its own drawing (`Face._lay`). So every view has the same expression, the eyes of all are on the same thing, and what hangs
is in all of them as late, on one spring: at a change nothing starts anew.

**The views meet.** All turn about one neck, and where two change places, the eyes and the mouth of the one are where the other has them: each
view goes there by half of what they are apart, and is as it was drawn when it is seen from its own side. So does the outline of the hair (`Swell`):
the locks are others, but the head stays as wide and as high all round."""

from __future__ import annotations

import math
import weakref
from typing import Mapping, NamedTuple

import numpy as np

from palladion import expr as X
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from .drawn import One
from .face import ACROSS, AHEAD
from .form import Turn, leaning
from .head import ASLANT, Acting, Does, Face, Spot
from .neck import ALONG, BENDS, Stand, UnderJaw
from .points import Place
from .reads import Pair, place_of, write
from .skeleton import SIDES, _list
from .spring import Spring

#: How far from its view a drawing holds, in radians: so far a gaze takes the head round past the last one.
HOLDS = .45
#: How far before the picture what the head looks at is thought to be, in its widths: to what is beside it, it turns aside.
BESIDE = .5
#: A view as near as this to straight on, from before or behind, is its own mirror picture.
STRAIGHT = .2
#: How much less high a mouth opens that is seen from the side.
LESS = .2
#: Views farther from one another than this don't meet: there is nothing to say where the one would have what the other shows.
APART = 2.2


class Head(Acting):
    """A head that turns all the way: `head = P.Head(front, quarter, side)`, a `P.Face` for each side it is drawn from, and then all that a face takes:
    `head.animate.set("happy", turn=1.1)`, `head.animate.look_at(bird, head=.8)`, `P.Act(head, {.4: {"turn": -1.57}, 1: "sad"})`, on a figure too.

    `turn` is how far round it looks, in radians, whatever it is drawn from: 0 at us, 1.57 to positive x, seen from the side, -1.57 the other
    way, 3.14 away from us; `nod` likewise. It begins as its first view was drawn. Each view is shown where it is the nearest.

    The views are drawn in one size. They are put with their necks (`neck=`) on that of the first, and meet by the eyes and the mouth where
    they change. Hair, a hat and what hangs belong to each view, so add them to it before: `side.add(hair, over=1.3, loose=P.Spring(2.4, .26))`.

    `body`: the neck and the shoulders under all of them, drawn by themselves from the front, the neck going on up behind the jaw; the views are then
    drawn without a neck, and it stays one and the same through every change of view. `collar`, `bends`, `follows`: as of a `P.Face`.

    `mirrored`: a side that no view is drawn from has the mirror picture of the one across from it, whose left eye is then the head's right one;
    False for a head that isn't the same on both sides. `alive`: it blinks by itself, as its views do unless given."""

    _TYPE = "Head"
    _farther = 1.0  # or the hair of two views would not be at one angle where they change

    def __init__(self, *views, body: Mobject | None = None, collar=None, follows: float | None = None, bends: float | None = None, mirrored: bool = True,
                 alive: float | None = None, key: str | None = None, **layer):
        _check(views, body)
        first, neck = views[0], _neck(views[0])
        for v in views[1:]:
            v.shift((*(neck - _neck(v)), 0.0))
        self.views = (*views, *(_mirrors(views, neck) if mirrored else ()))
        self._sides = seen = tuple(_Seen.of(v) for v in self.views)
        for i, a in enumerate(seen):
            if any(abs(_round(a.at - b.at)) < 1e-3 for b in seen[:i]):
                raise ValueError(f"two views are drawn from one side, {a.at:.2f}: say `view=` of each, 0 from the front, 1.57 from the side")
        #: The views that have each place, seen in them or not.
        self._where = {n: has for n in ("right eye", "left eye", "mouth", "chin") if (has := [i for i, s in enumerate(seen) if s.own(n) in s.view._middle])}
        s = min(seen, key=lambda s: abs(s.at))  # the one nearest to the front, by which it looks
        size, form = math.sqrt(abs(np.linalg.det(s.M))), s.view.form
        self._eyes_at = np.mean([s.place(n, 0.0) for n in ("right eye", "left eye") if n in self._where and seen.index(s) in self._where[n]] or [s.M @ form.centre + s.t], axis=0)
        self._far = BESIDE * 2 * size * float(form.radii[0])
        ends = (-100.0, 100.0) if any(abs(v.at) > math.pi / 2 + HOLDS for v in seen) else (min(v.at for v in seen) - HOLDS, max(v.at for v in seen) + HOLDS)
        self._round_by = ends, (-.4, .4)
        self._acts(first.features, {n: e for v in views[::-1] for n, e in v.expressions.items()}, s.M @ form.centre + s.t, size * form.radii, self._eyes_at,
                   max(v.alive for v in views) if alive is None else alive, turn=seen[0].at, nod=float(first.form.view[1]))
        self._does: dict = {}  # what is decided, as the views read it
        self._springs: dict = {}  # the values by which what hangs comes after, for each spring there is in the views
        own = next((v for v in seen if v.view._stand is not None), None)  # whose neck is drawn with it
        if own is not None or collar is not None or body is not None:
            its = own and own.view._stand
            self._stand = Stand(neck, collar if collar is not None or own is None else own.M @ its.collar + own.t, half=size * form.radii[0], view=(0.0 if body is not None else seen[0].at, first.form.view[1]),
                                follows=(its.follows if own else ALONG) if follows is None else follows, bends=(its.bends if own else BENDS) if bends is None else bends)
        self._meets, self._edges = _meets(seen), _edges(seen)
        self._beside = _swell(seen, self._meets)
        # A mouth opens as high in every view as in the one nearest to the front, less by a little from the side, where there is only the chin below it.
        size = lambda s: math.sqrt(abs(np.linalg.det(s.M))) * s.view.features.high  # noqa: E731
        high = size(min((s for s in seen if "mouth" in s.view._shows), key=lambda s: abs(s.at), default=seen[0]))
        self._tall = [high / size(s) * (1 - (LESS * math.sin(s.at) ** 2 if s.view.form.side else 0)) for s in seen]
        super().__init__(key=key, **layer)
        self._shown = self._own(Pair())
        if body is not None:
            self._put_body(body, [(s.view._under, s.M, s.t) for s in seen])
        for i, v in enumerate(self.views):
            v._head = weakref.ref(self)
            one = One(v)
            super().add(one)
            one.visible = X.eq(self._shown.node.read("value", 0), float(i))
        for n in self._where:
            self._places[n] = Spot(self, n, self._rest(n))
        self._looks_from_here()
        self._bind()
        self._members_changed()
        self._settle()

    def __repr__(self) -> str:
        return f"<Head, seen from {_list(f'{s.at:.2f}' for s in sorted(self._sides, key=lambda s: s.at))}>"

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0]:
            for v in self.views:
                v._head = weakref.ref(self)

    def add(self, *mobjects) -> "Head":
        """Its views are all it is made of: what goes with the head goes on each of them before."""
        if part := next((m for m in mobjects if not getattr(m, "_VALUE", False)), None):
            raise TypeError(f"{part!r} is drawn from one side, as the views are: add it to that one before, `side.add(hat, over=1.1)`, then "
                            "`P.Head(front, side)`. What follows the head goes on the scene: `fly.always.move_to(head[\"left eye\"])`")
        return super().add(*mobjects)

    def __getitem__(self, name):
        """`head["left eye"]`, `head["mouth"]`, `head["chin"]`: a place to follow; `head["left eye iris"]`, `head["teeth"]`: what is drawn there, in
        all views that show it."""
        if isinstance(name, str):
            if name in self._places:
                return self._places[name]
            if found := [h for s in self._sides for among in s.view._pieces.values() for h, *_, called in among if called == s.own(name)]:
                from palladion.mobject.collection import VGroup

                return VGroup(*found)
        return super().__getitem__(name)

    # -- what follows from what is said ------------------------------------------------------
    def _rest(self, name: str) -> tuple[float, float]:
        if name not in self._where:
            return self._looks_out
        return tuple(map(float, self._sides[self._nearest(name, 0)].place(name, self._sides[0].at)))

    def _nearest(self, name: str, view: int) -> int:
        """The view that has a place, itself or the one nearest to it."""
        return min(self._where[name], key=lambda i: abs(_round(self._sides[i].at - self._sides[view].at)))

    def _looks(self, name: str, aside, up, read) -> tuple:
        """By angles: from far to one side the point itself would come in late and at once. A head that has gone all the way round finds
        the point before it again, and one whose back is to us is between the two ways to it."""
        (x, y), far = self._looks_out, self._far
        turns = aside / (2 * math.pi)
        round_ = 2 * math.pi * (X.floor(turns) + X.smoothstep(turns - X.floor(turns), over=(.3, .7)))
        for there, share in self._goals(name):
            aside, up = aside + (X.arctan2(there[0] - x, far) + round_ - aside) * share, up + (X.arctan2(there[1] - y, far) - up) * share
        return aside, up, read(self._hands[name][0])

    def _kept(self, name, *values) -> tuple:
        """One or two values worked out here once, as all views read them; numbers as they are."""
        values = tuple(map(fold, values))
        if not any(isinstance(v, X.Expr) for v in values):
            return values
        if name not in self._does:
            self._does[name] = self._own(Pair())
        node = self._does[name].node
        write(node, "value", (*values, 0.0)[:2])
        return tuple(node.read("value", i) if isinstance(v, X.Expr) else v for i, v in enumerate(values))

    def _write_out(self) -> None:
        turn, look, blink, *_ = self._decide()
        yaw, pitch, roll = turn[:3]
        (yaw, pitch), (roll, blink) = self._kept("turn", yaw, pitch), self._kept("tilt", roll, blink)
        pose = {c: v.node.read("value", 0) for c, v in self._said.items() if c[1][0] == "drawing"}
        round_, = self._kept("round", X.mod(yaw + math.pi, 2 * math.pi) - math.pi if isinstance(yaw, X.Expr) else _round(yaw))
        # The one whose side is nearest, the same for all of a frame's exposure.
        which, shown = self._edges[-1][1] if self._edges else 0.0, self._shown.node
        for (_, before), (edge, _) in reversed([*zip([self._edges[-1], *self._edges[:-1]], self._edges)] if self._edges else ()):
            which = X.where(X.lift(round_) < edge, before, which)
        which = fold(which)
        write(shown, "value", (which, 0.0))
        shown._stepped = Stepped(lambda dt: [(shown, lambda _: (which, 0.0))], hold=True)
        turn, stands = self._standing(Turn(yaw, pitch, roll), yaw, pitch)
        at, stands = self._kept("at", turn.x, turn.y), self._kept("stands", *stands)
        self._turn_body(Turn(yaw, pitch, roll, *at), stands)
        # Shoulders that are drawn in one with a view are as they are drawn when it is seen from its own side, and turn as far as the others do.
        own = self._body is None and self._stands is None and any(s.shoulders for s in self._sides)
        body, = self._kept("body", self._body_turned(yaw)) if own else (0.0,)
        lean, = self._kept("lean", leaning(yaw, pitch, roll))
        # Straight ahead is the middle of an eye that is seen from the front and its front edge from the side, and between them in between.
        look = self._kept("look", look[0] + AHEAD / ACROSS * X.clip(X.sin(X.lift(yaw)) / math.sin(ASLANT), -1.0, 1.0), look[1])
        late = {how: self._behind(how, Turn(yaw, pitch, roll)) for how in dict.fromkeys(w[2]["spring"] for v in self.views for w in v._ways.values() if w[2] is not None)}
        for i, s in enumerate(self._sides):
            v, off = s.view, {n: s.inwards(*by) for n, by in self._off(i, round_, lean, at).items()}
            turn = Turn(s.other_way(yaw) - v.form.view[0], pitch - v.form.view[1], s.other_way(roll), *off.pop("whole"))

            def later(values: Mapping, s=s, turn=turn) -> Turn:
                (aside, up), (tilt,), by = late[values["spring"]]
                x, y = s.inwards(*by)
                return Turn(turn.yaw + s.other_way(aside), turn.pitch + up, turn.roll + s.other_way(tilt), turn.x + x, turn.y + y)

            v._unsettled = False
            does = Does(turn, (s.other_way(look[0]) - v.features.ahead / ACROSS, look[1]), blink, s.other_way(lean), {s.own(n): by for n, by in off.items()}, self._tall[i],
                        (s.other_way(stands[0]), s.other_way(body) - self._stand.turned(v.form.view[0], math) if own and s.shoulders else s.other_way(stands[1])), tuple(self._nearness(row, round_) for row in self._beside[i]))
            v._lay(does, {(s.own(part), what): w for (part, what), w in pose.items()}, later)
        for n in self._where:
            at = None
            for i in range(len(self.views)):
                s = self._sides[self._nearest(n, i)]
                node = s.view._places[s.own(n)].node
                there = s.outwards(*(node.read("translation", k) for k in (0, 1)))
                at = there if at is None else tuple(X.where(X.eq(shown.read("value", 0), float(i)), a, b) for a, b in zip(there, at))
            write(self._places[n].node, "translation", (*map(fold, at), 0.0))
            write(self._places[n].node, "angle", fold(lean))

    def _off(self, view: int, yaw, lean, at: tuple) -> dict:
        """How far a view is moved so that it meets the next, the whole and a feature of it besides, tilted with the head; `yaw` from -pi to pi; `at`: how
        far its neck carries it."""
        out, table = {}, X.SampledTable(-math.pi, math.pi, self._meets.reshape(len(ROUND), -1)) if isinstance(yaw, X.Expr) else None
        level = not isinstance(lean, X.Expr) and lean == 0
        c, s = X.cos(lean), X.sin(lean)
        for k, name in enumerate(MOVED):
            x = y = 0.0
            if np.any(self._meets[:, view, k]):
                row = 2 * (view * len(MOVED) + k)
                x, y = (X.sampled(table, yaw, row + i) if table is not None else float(np.interp(yaw, ROUND, self._meets[:, view, k, i])) for i in (0, 1))
            elif k:
                continue
            out[name] = (x, y) if level else (c * x - s * y, s * x + c * y)
        out["whole"] = tuple(a + b for a, b in zip(out["whole"], at))
        return out

    def _nearness(self, row: np.ndarray, yaw):
        return X.sampled(X.SampledTable(-math.pi, math.pi, row[:, None]), yaw, 0) if isinstance(yaw, X.Expr) else float(np.interp(yaw, ROUND, row))

    def _behind(self, how: Spring, turn: Turn) -> tuple:
        """How far what hangs is behind the head: aside and up, tilted, and out of its place."""
        if how not in self._springs:
            self._springs[how] = self._late(how)
        late = self._later(turn, self._springs[how])
        return (self._kept((how, "turn"), late.yaw - turn.yaw, late.pitch - turn.pitch), self._kept((how, "tilt"), late.roll - turn.roll),
                self._kept((how, "at"), late.x, late.y))

    # -- in a figure -----------------------------------------------------------------------
    def _stand_on(self, body: Place, head: Place) -> None:
        super()._stand_on(body, head)
        M, t = self._stands[2:]
        for s in self._sides:
            if s.view._collar is not None:
                s.view._stands = body, head, M @ s.M, M @ s.t + t


class _Seen(NamedTuple):
    """A view as the head has it. `M`, `t` take its coordinates to the head's; `way` is -1 where they mirror it; `at` is the side it shows."""

    view: Face
    M: np.ndarray
    t: np.ndarray
    way: int
    at: float

    @staticmethod
    def of(view: Face) -> "_Seen":
        M, t = place_of(view)
        way = 1 if np.linalg.det(M) > 0 else -1
        return _Seen(view, M, t, way, _round(way * view.form.view[0]))

    def own(self, name: str) -> str:
        """What the view calls a feature: a mirrored one's left eye is the head's right one."""
        side, _, rest = name.partition(" ")
        return f"{SIDES[1 - SIDES.index(side)]} {rest}" if self.way < 0 and side in SIDES else name

    @property
    def shoulders(self) -> bool:
        """Whether some are drawn in one with it."""
        return self.view._stand is not None and self.view._stand.wide > 0

    def at_the_edge(self, name: str) -> bool:
        """The far eye of a face seen from the side: it stays where the face has it, for past it there is nothing to draw it on."""
        form, own = self.view.form, self.own(name)
        return form.side and own in self.view._shows and own == f"{SIDES[0 if math.sin(form.view[0]) > 0 else 1]} eye"

    def other_way(self, v):
        return v if self.way > 0 else -v

    def inwards(self, x, y) -> tuple:
        """A way of the head's in the view."""
        (a, b), (c, d) = np.linalg.inv(self.M).tolist()
        return a * x + b * y, c * x + d * y

    def outwards(self, x, y) -> tuple:
        """A place in the view in the head."""
        (a, b), (c, d) = self.M.tolist()
        return a * x + b * y + float(self.t[0]), c * x + d * y + float(self.t[1])

    def place(self, name: str, yaw: float) -> np.ndarray:
        """Where a feature is in the head's coordinates as the view has it that is turned so."""
        form = self.view.form
        return self.M @ form.at([self.view._middle[self.own(name)]], Turn(self.way * yaw - form.view[0]))[0] + self.t


#: The turns at which it is told how far the views are moved, and what of them is: all of a view, and each feature besides.
ROUND, MOVED = np.linspace(-math.pi, math.pi, 361), ("whole", "right eye", "left eye", "mouth")


def _meets(seen: tuple) -> np.ndarray:
    """How far each view is moved at each of the turns `ROUND`, so that what two of them show is at one place where they change: turns x views x
    what is moved (`MOVED`) x 2."""
    out = np.zeros((len(ROUND), len(seen), len(MOVED), 2))
    for i, j, half in _neighbours(seen):
        a, b = seen[i], seen[j]
        seen_in = lambda s: {n for n in MOVED if s.own(n) in s.view._shows}  # noqa: E731
        if not 0 < half <= APART / 2 or not (both := seen_in(a) & seen_in(b)):
            continue
        off = {n: (b.place(n, a.at + half) - a.place(n, a.at + half)) / 2 for n in MOVED if all(s.own(n) in s.view._middle for s in (a, b))}
        off["whole"] = whole = np.mean([off[n] for n in both], axis=0)
        for k, s, way in ((i, a, 1), (j, b, -1)):  # nothing where it is seen from its own side, all of it where they change
            for n, by in off.items():
                if not s.at_the_edge(n):
                    out[:, k, MOVED.index(n)] += _near(s, way, half)[:, None] * way * (by if n == "whole" else by - whole)
    return out


def _neighbours(seen: tuple) -> list[tuple[int, int, float]]:
    """Which views change places, each with the next one round to positive x, and half of how far they are apart."""
    order = sorted(range(len(seen)), key=lambda i: seen[i].at)
    return [(i, j, ((seen[j].at - seen[i].at) % (2 * math.pi)) / 2) for i, j in zip(order, [*order[1:], order[0]])]


def _near(s: _Seen, way: int, half: float) -> np.ndarray:
    """How near a view is, at each of the turns `ROUND`, to changing places with the one beside it, `way` 1 to positive x: 1 where it does."""
    u = np.clip((way * _round(ROUND - s.at) / half - .1) / .9, 0, 1)
    return u * u * (3 - 2 * u)


#: How many directions the outline of a head is taken in, and how far it is evened out along them, in radians: its mass and not its locks.
RAYS, EVEN = 90, .24


class Swell:
    """What lies about a head and goes in or out, toward the outline that the view beside it has: nothing near the middle, all of it at the outline.
    `placed`: where places of the drawing are, in the head, as the two change; `reach` how far out the outline is there in each of `RAYS` directions
    from `centre`, and `by` how far that goes; `Mi`: from the head's ways to the drawing's. Its two values are what of that goes aside and up."""

    def __init__(self, placed, centre: np.ndarray, reach: np.ndarray, by: np.ndarray, Mi: np.ndarray):
        self.placed, self.centre, self.reach, self.by, self.Mi = placed, centre, reach, by, Mi

    def __len__(self) -> int:
        return 2

    def weights(self, points) -> np.ndarray:
        d = self.placed(np.asarray(points, float).reshape(-1, 2)) - self.centre
        r, k = np.linalg.norm(d, axis=1), (np.arctan2(d[:, 1], d[:, 0]) / (2 * math.pi) % 1) * RAYS
        of = lambda row: np.interp(k, np.arange(RAYS + 1), np.r_[row, row[0]])  # noqa: E731
        u = np.clip((r / of(self.reach) - .4) / .5, 0, 1)
        return (d / np.maximum(r, 1e-9)[:, None] * (u * u * (3 - 2 * u) * of(self.by))[:, None]) @ self.Mi.T

    def slopes(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        h = 1e-4 * float(self.reach.max())
        return np.stack([(self.weights(p + e) - self.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], axis=1)


def _swell(seen: tuple, meets: np.ndarray) -> list[list[np.ndarray]]:
    """Has the hair of the views meet where they change places, and gives for each view how near it is to each of those beside it."""
    of, beside = [{} for _ in seen], [[] for _ in seen]
    for i, j, half in _neighbours(seen):
        if not 0 < half <= APART / 2 or not all(any(_is_hair(how) for how in seen[k].view._art) for k in (i, j)):
            continue
        yaw = seen[i].at + half
        placed = {k: {how: _placed(seen[k], how, yaw, _whole(meets, k, yaw)) for how in seen[k].view._art} for k in (i, j)}
        centre = np.mean([seen[k].M @ seen[k].view.form.centre + seen[k].t for k in (i, j)], axis=0)
        reach = {k: _reach(np.concatenate([placed[k][how](_outline(seen[k].view, how, shape)) for how, them in seen[k].view._art.items() for _, shape, *_ in them]), centre) for k in (i, j)}
        for k, other, way in ((i, j, 1), (j, i, -1)):
            by, Mi = (reach[other] - reach[k]) / 2, np.linalg.inv(seen[k].M)
            for how in filter(_is_hair, seen[k].view._art):
                of[k].setdefault(how, []).append(Swell(placed[k][how], centre, reach[k], by, Mi))
            beside[k].append(_near(seen[k], way, half))
    for s, swells in zip(seen, of):
        if swells:
            s.view._goes_toward(swells)
    return beside


def _is_hair(how: tuple) -> bool:
    return how[0] > 1.1


def _whole(meets: np.ndarray, view: int, yaw: float) -> np.ndarray:
    """How far a view is moved where it changes places with another at `yaw`."""
    return np.array([np.interp(_round(yaw), ROUND, meets[:, view, 0, k]) for k in (0, 1)])


def _placed(s: _Seen, how: tuple, yaw: float, off: np.ndarray):
    """Where a drawing of a view has its places in the head that is turned so."""
    form, (way, _, late) = s.view.form, s.view._ways[how]
    turn = Turn(_round(s.way * yaw - form.view[0]))
    if isinstance(way, UnderJaw) or how[2] == "body":
        (x, y), upper, round_ = s.view._stand.poses(0.0, 0.0, 0.0)
        below = upper, (s.view._collar_now(np), round_)
        pose = below if how[2] == "body" else ((turn, (0.0, 0.0)), below)
    else:
        pose = (turn, turn) if late is not None else turn, (0.0, 0.0)
    moved = way.moved(*pose)
    return lambda p: (p + way.weights(p) @ moved) @ s.M.T + s.t + off


def _outline(view: Face, how: tuple, shape) -> np.ndarray:
    """Points along what there is of a view's head: its hair, and of what is drawn in one with it nothing below."""
    p = _along(shape)
    return p if _is_hair(how) else p[view._is_head(p)]


def _along(shape) -> np.ndarray:
    """Points along an outline of cubics, close enough for a silhouette."""
    p = shape.points
    return np.concatenate([p, (p[1:] + p[:-1]) / 2, (3 * p[1:] + p[:-1]) / 4, (p[1:] + 3 * p[:-1]) / 4])


def _reach(points: np.ndarray, centre: np.ndarray) -> np.ndarray:
    """How far out points go from the centre in each of `RAYS` directions, evened out."""
    d = points - centre
    k = np.floor((np.arctan2(d[:, 1], d[:, 0]) / (2 * math.pi) % 1) * RAYS).astype(int) % RAYS
    far = np.zeros(RAYS)
    np.maximum.at(far, k, np.linalg.norm(d, axis=1))
    known = np.flatnonzero(far)
    far = np.interp(np.arange(RAYS), known, far[known], period=RAYS)
    a = np.abs(np.arange(RAYS) - RAYS // 2) * 2 * math.pi / RAYS
    w = np.exp(-.5 * (a / EVEN) ** 2)
    return np.real(np.fft.ifft(np.fft.fft(far) * np.fft.fft(np.roll(w / w.sum(), -(RAYS // 2)))))



def _edges(seen: tuple) -> list[tuple[float, float]]:
    """The turns from which on each view is the nearest, from -pi on, and which it is."""
    order = sorted(range(len(seen)), key=lambda i: seen[i].at)
    return sorted((_round(seen[i].at + ((seen[j].at - seen[i].at) % (2 * math.pi)) / 2), float(j)) for i, j in zip(order, [*order[1:], order[0]]) if i != j)


def _round(a):
    """An angle from -pi to pi."""
    return (a + math.pi) % (2 * math.pi) - math.pi


def _neck(view: Face) -> np.ndarray:
    M, t = place_of(view)
    return M @ view.form.neck + t


def _mirrors(views, neck: np.ndarray) -> list[Face]:
    """The mirror pictures of the views that are drawn from a side where no other is across from them."""
    at = [_Seen.of(v).at for v in views]
    from palladion.mobject.plain_reads import deepcopy_at_line

    return [deepcopy_at_line(v, {}, own=True).flip(about_point=(*neck, 0.0)) for v, a in zip(views, at)
            if abs(math.sin(a)) > math.sin(STRAIGHT) and all(abs(_round(-a - b)) > HOLDS for b in at)]


def _check(views, body) -> None:
    if not views:
        raise ValueError("a head has one view at least: `P.Head(front, quarter, side)`, each a `P.Face`")
    if odd := next((v for v in views if not isinstance(v, Face)), None):
        raise TypeError(f"a head is made of `P.Face`s, one for each side it is drawn from, not of {odd!r}")
    for i, v in enumerate(views):
        if v._body is not None:
            raise ValueError("the body is the head's, the same under every view: `P.Head(front, side, body=bust, collar=...)`")
        if body is not None and v._stand is not None:
            raise ValueError("a view with a `collar=` has its neck drawn with it, and `body` is the neck under all of them: draw the views without one, or give no body")
        if v._head is not None or any(v is w for w in views[:i]):
            raise ValueError(f"{v!r} is a view of a head already: give this one a copy of it, `side.copy()`")
        if v._said or v._hands:
            raise ValueError("a view has been told what to do: say it of the head, `head.set(\"happy\")`, and every view of it does so")
        for part, shapes in views[0].features.drawings.items():
            if other := set(shapes) ^ set(v.features.drawings[part]):
                raise ValueError(f"one view has a shape {sorted(other)[0]!r} for the {part} and another hasn't: give each the same `shapes=`")


__all__ = ["Head"]
