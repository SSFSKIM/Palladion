"""`P.Head`: a head drawn from several sides, front, three-quarter, side and back, that turns all the way and acts as one face.

**Each view is shown where it is the nearest, and turns by what is left.** A drawing on its form (`form`) is good for some 25 degrees either
way, so between two views both stand at the same angle where they change. Which one it is follows from the turn alone.

**All is decided once** (`head.Acting._decide`), how the head is turned, what it looks at, where its lids are, and handed to each view, which
lays it out on its own drawing (`View.lay`). So every view has the same expression, the eyes of all are on the same thing, and what hangs
is in all of them as late, on one spring: at a change nothing starts anew.

**Nobody sees the one drawing replaced by the other.** All turn about one neck, and on the way to where two change, each goes toward the other
(`meets`): skin and hair to where the other has the same places, which are found by laying the two pictures over each other, an eye, a brow and a mouth
into the other's shape, and what only one of them shows, a far eye, a far ear, the hair of the nape, out of sight. In the middle both are one shape,
whatever the head and the face do, and each is as it was drawn when it is seen from its own side. There the one's paint goes over into the other's, so
much of the one and the rest of the other in one cover, so nothing is seen through and no edge grows. It takes a quarter of a second at most and is held
by nothing: two paintings half and half are none, and a head may stop anywhere (`Head._goes_over`). So the frame of a change goes by the frames before it, as hair on a
spring does."""

from __future__ import annotations

import math
import weakref
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject
from palladion.mobject.sides import gone_by_now, gone_round
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from .drawn import One
from .edge import NEAR, fair, may_be_ears
from .face import ACROSS, AHEAD, CORNERS
from .form import Form, Turn, leaning
from .head import ASLANT, LAGS, Acting, Does, Face, Spot, held_to
from .meets import Lies, Painted, Whole, drawn_back, looks, met, out_of_sight, painted, returning, toward
from .neck import ALONG, BENDS, Stand, UnderJaw
from .points import Place
from .reads import Pair, _script, held, hold, place_of, write
from .skeleton import SIDES, _list
from .spring import Spring
from .twins import Along, back, large, nearest, onto, pairs, whole_pairs
from .uncovers import drawn, uncovers
from .view import Beside, Kept, Own, View, from_there

#: How far from its view a drawing holds, in radians: so far a gaze takes the head round past the last one.
HOLDS = .45
#: How far before the picture what the head looks at is thought to be, in its widths: to what is beside it, it turns aside.
BESIDE = .5
#: A view as near as this to straight on, from before or behind, is its own mirror picture.
STRAIGHT = .2
#: How much less high a mouth opens that is seen from the side.
LESS = .2
#: Views farther from one another than this change at once: there is nothing to say where the one would have what the other shows.
APART = 2.2
#: How far to each side of a change the two are one shape and may both be there, in radians.
OVER = .06
#: How long that takes at most, in seconds, and how much farther than the middle of the change, as a share of it, a head turns before it begins: one that
#: sways there does not go to and fro between the two.
LASTS, STAYS = .25, .1
#: Of two views of which this much, as a share of what they cover, is seen of one alone, it takes a quarter as long: a lock that only one has would fade there. And
#: in how short a time a head goes through a change that is changed at once.
ALONE, QUICK = .1, .17
#: As the camera goes round it: how far a body that is drawn from the front alone turns at the most, and how far over it, or under it, it is seen from at the
#: most, in radians.
BODY, OVER_IT = .8, .35


class Head(Acting):
    """A head that turns all the way: `head = P.Head(front, quarter, side)`, a `P.Face` for each side it is drawn from, and then all that a face takes:
    `head.animate.set("happy", turn=1.1)`, `head.animate.look_at(bird, head=.8)`, `P.Act(head, {.4: {"turn": -1.57}, 1: "sad"})`, on a figure too.

    `turn` is how far round it looks, in radians, whatever it is drawn from: 0 at us, 1.57 to positive x, seen from the side, -1.57 the other
    way, 3.14 away from us; `nod` likewise. It begins as its first view was drawn. Each view is shown where it is the nearest.

    The views are drawn in one size, and 30 to 50 degrees from one to the next. They are put with their necks (`neck=`) on that of the first, and where
    two change the one goes over into the other: say where the tip of the nose is in each that shows it before the cheek (`nose=`). Hair, a hat and what
    hangs belong to each view, so add them to it before: `side.add(hair, over=1.3, loose=P.Spring(2.4, .26))`.

    `body`: the neck and the shoulders under all of them, drawn by themselves from the front, the neck going on up behind the jaw; the views are then
    drawn without a neck, and it stays one and the same through every change of view. `back`: the same drawn from behind, for the views that are.
    `collar`, `bends`, `follows`: as of a `P.Face`.

    In the world, `head.at_distance(20)`, it is seen from where the camera is: `scene.camera.animate.orbit(1.57)` shows its side. `turn` stays what it does itself.

    `mirrored`: a side that no view is drawn from has the mirror picture of the one across from it, whose left eye is then the head's right one;
    False for a head that isn't the same on both sides. `alive`: it blinks by itself, as its views do unless given."""

    _TYPE = "Head"
    _farther = 1.0  # or the hair of two views would not be at one angle where they change
    #: How far round it, and over it, the camera has gone in the world; and how much of that its drawings show.
    _seen_from = _shown_from = None
    _from_line = False  # whether the first of these is what a line of the script has it go by (`_settle`)

    def __init__(self, *views, body: Mobject | None = None, back: Mobject | None = None, collar=None, follows: float | None = None, bends: float | None = None, mirrored: bool = True,
                 alive: float | None = None, key: str | None = None, **layer):
        _check(views, body, back)
        first, neck = views[0], _neck(views[0])
        for v in views[1:]:
            v.shift((*(neck - _neck(v)), 0.0))
        across = _mirrored(views) if mirrored else []
        self.views = (*views, *_mirrors([views[i] for i in across], neck))
        seen, mirrors = [_Seen.of(v) for v in self.views], {len(views) + k: i for k, i in enumerate(across)}
        for i, a in enumerate(seen):
            if any(abs(_round(a.at - b.at)) < 1e-3 for b in seen[:i]):
                raise ValueError(f"two views are drawn from one side, {a.at:.2f}: say `view=` of each, 0 from the front, 1.57 from the side")
        self._several = len(seen) > 1
        for i, s in enumerate(seen):
            s.view._let_go()
            seen[i] = s._replace(its=s.view._as_drawn(not self._several) if i not in mirrors else seen[mirrors[i]].its)
        self._sides = seen = tuple(seen)
        #: The views that have each place, seen in them or not.
        self._where = {n: has for n in ("right eye", "left eye", "nose", "mouth", "chin") if (has := [i for i, s in enumerate(seen) if s.own(n) in s.view._middle])}
        s = min(seen, key=lambda s: abs(s.at))  # the one nearest to the front, by which it looks
        size, form = math.sqrt(abs(np.linalg.det(s.M))), s.view.form
        self._eyes_at = np.mean([s.place(n, 0.0) for n in ("right eye", "left eye") if n in self._where and seen.index(s) in self._where[n]] or [s.M @ form.centre + s.t], axis=0)
        self._far = BESIDE * 2 * size * float(form.radii[0])
        ends = (-100.0, 100.0) if any(abs(v.at) > math.pi / 2 + HOLDS for v in seen) else tuple(end(held_to(v.at, v.view._edge_at, HOLDS)[k] for v in seen) for k, end in enumerate((min, max)))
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
        kept = Kept()
        for s in seen:
            View(s.view, s.its, kept, self)
        self._next_views, self._met, self._last = _join(seen, self._meets, mirrors)
        if self._several:
            self._lags = LAGS
        # A mouth opens as high in every view as in the one nearest to the front, less by a little from the side, where there is only the chin below it.
        size = lambda s: math.sqrt(abs(np.linalg.det(s.M))) * s.view.features.high  # noqa: E731
        high = size(min((s for s in seen if "mouth" in s.view._in_sight), key=lambda s: abs(s.at), default=seen[0]))
        self._tall = [high / size(s) * (1 - (LESS * math.sin(s.at) ** 2 if s.view.form.side else 0)) for s in seen]
        super().__init__(key=key, **layer)
        self._shown, self._comes = self._own(Pair()), self._own(ValueTracker(0.0))
        if self._several:
            self._which_change, self._change_comes = self._own(Pair()), self._own(ValueTracker(-1.0))  # which change of view it is in, and how far: `_goes_over`
        if body is not None:
            behind = [abs(s.at) > math.pi / 2 + STRAIGHT and back is not None for s in seen]
            for it, side in ((body, None), (back, "back")):
                if under := [(s.view._under, s.M, s.t) for s, there in zip(seen, behind) if there is (side is not None)]:
                    self._put_body(it, under, side)
        for i, v in enumerate(self.views):
            v._head = weakref.ref(self)
            one = One(v)
            super().add(one)
            if not self._several:
                one.visible = X.eq(held(self._shown, self._comes), float(i))
                continue
            one.visible, one.node.layer_opacity = self._is_there(i)
            one.node.blend = fb.BlendMode.PlusLighter  # what there is of the one and of the other is all there is: nothing is ever seen through
        for n in self._where:
            self._places[n] = Spot(self, n, self._rest(n))
        self._bind()
        self._members_changed()
        self._settle()

    def __repr__(self) -> str:
        return f"<Head, seen from {_list(f'{s.at:.2f}' for s in sorted(self._sides, key=lambda s: s.at))}>"

    def _faces(self) -> tuple:
        return self.views

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0]:
            for v in self.views:
                v._head = weakref.ref(self)
                v._as.head = v._head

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
            if found := [h for s in self._sides for h in s.view._called(s.own(name))]:
                from palladion.mobject.collection import VGroup

                return VGroup(*found)
        return super().__getitem__(name)

    # -- as the camera goes round it (`mobject/sides.py`) ---------------------------------------
    @property
    def _shows_sides(self) -> bool:
        """A head by itself does. One on a figure stays as that is drawn, from one side."""
        return self._several and self._carried_by is None

    def _seen_middle(self) -> tuple:
        (x, y), read = self._centre, self.node.read_world
        return read(0) * x + read(4) * y + read(12), read(1) * x + read(5) * y + read(13)

    def _seen_by(self, camera) -> None:
        """Handed over with the scene's camera, or None."""
        seen = gone_round(self, camera) if self._shows_sides else None
        if seen is None and self._seen_from is None:
            return
        self._seen_from, self._from_line, self._unsettled = seen, False, True
        self._settle()

    def _settle(self) -> None:
        """What a line of the script reads of it, or has it do, is of what is seen from where the camera is by then: two values that the script knows and the film
        never asks for, as the scene is handed over with its camera (`_seen_by`)."""
        real = self._itself
        if _script() is not None and (real._seen_from is None or real._from_line):  # else the scene has been handed over
            by = gone_by_now(real) if real._shows_sides else None
            if (by is None) != (real._seen_from is None):
                if by is not None and "gone round" not in real._does:
                    real._does["gone round"] = real._own(Pair())
                real._from_line, real._seen_from = by is not None, None if by is None else tuple(real._does["gone round"].node.read("value", i) for i in (0, 1))
                real._unsettled = True
            if by is not None:
                real._does["gone round"].node._says_now = lambda: gone_by_now(real) or by
        super()._settle()

    def _lamp(self, how) -> Callable | None:
        """What lights its body stays in the world too."""
        if self._seen_from is None:
            return None
        x, y = self._stand.collar.tolist()

        def lamp(place: Sequence, far: bool) -> tuple[tuple, float]:
            at = place if far else (place[0] - x, place[1] - y, place[2])
            at = from_there(at, *self._shown_from)
            return tuple(map(fold, at if far else (at[0] + x, at[1] + y, at[2]))), 1.0

        return lamp

    def _as_seen(self, turn: Turn) -> tuple[Turn, tuple]:
        """The turn that it is seen in from where the camera is, and by how much of the way round and over it that is. A tilt and what is seen from above are a
        nod as far as its face is toward us, and nothing where it is seen from the side: no view is drawn from up there."""
        round_, over = self._seen_from
        (least, most), yaw = self._round_by[0], X.lift(turn.yaw)
        if most - least < 2 * math.pi:  # from behind there is nothing of it, and it goes back to its other side as the camera passes there
            reach = lambda v: X.sampled(X.SampledTable(-math.pi, math.pi, _within(ROUND, least, most)[:, None]), X.mod(v + math.pi, 2 * math.pi) - math.pi, 0)  # noqa: E731
            round_ = reach(yaw) - reach(yaw - round_)
        round_, over = self._shown_from = self._kept("seen from", round_, OVER_IT * X.tanh(X.lift(over) / OVER_IT))
        yaw = yaw - round_
        nod = (turn.roll * X.sin(round_) - over) * X.cos(yaw)
        return Turn(yaw, turn.pitch + nod, turn.roll * X.cos(round_) - X.sin(yaw) * nod), (round_, over)

    # -- what follows from what is said ------------------------------------------------------
    def _rest(self, name: str) -> tuple[float, float]:
        return tuple(map(float, self._sides[self._nearest(name, 0)].place(name, self._sides[0].at)))

    def _eyes_drawn(self) -> Sequence[float]:
        return min(self._sides, key=lambda s: abs(s.at)).view._eyes_at

    def _goes_to(self) -> tuple[tuple[float, float], tuple[float, float]]:
        real = self._itself
        if "_as_far" not in real.__dict__:
            its = [s.view._goes_to() for s in real._sides]
            turns = [sorted(_round(s.other_way(v) - s.at) + s.at for v in turn) for s, (turn, _) in zip(real._sides, its)]
            round_ = any(abs(s.at) > math.pi / 2 + HOLDS for s in real._sides)  # it goes all the way
            real._as_far = (-math.inf, math.inf) if round_ else (min(a for a, _ in turns), max(b for _, b in turns)), (max(n[0] for _, n in its), min(n[1] for _, n in its))
        return real._as_far

    def _nearest(self, name: str, view: int) -> int:
        """The view that has a place, itself or the one nearest to it."""
        return min(self._where[name], key=lambda i: abs(_round(self._sides[i].at - self._sides[view].at)))

    def _way_to(self, thing, turned) -> tuple:
        """A head that has gone all the way round finds the point before it again, and one whose back is to us is between the two ways to it."""
        aside, up = super()._way_to(thing, turned)
        turns = turned / (2 * math.pi)
        return aside + 2 * math.pi * (X.floor(turns) + X.smoothstep(turns - X.floor(turns), over=(.3, .7))), up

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
        turn, look, blink, _, opens, _ = self._decide()
        yaw, pitch, roll = turn[:3]
        (yaw, pitch), (roll, blink) = self._kept("turn", yaw, pitch), self._kept("tilt", roll, blink)
        own, from_ = Turn(yaw, pitch, roll), (0.0, 0.0)  # what hangs on it and the body come after its own turn: the camera swings nothing
        if self._seen_from is not None:
            (yaw, pitch, roll, *_), from_ = self._as_seen(own)
            (yaw, pitch), (roll,) = self._kept("seen", yaw, pitch), self._kept("seen tilt", roll)
        pose = self._shapes()
        round_, = self._kept("round", X.mod(yaw + math.pi, 2 * math.pi) - math.pi if isinstance(yaw, X.Expr) else _round(yaw))
        # The one whose side is nearest, the same for all of a frame's exposure.
        which = self._edges[-1][1] if self._edges else 0.0
        for (_, before), (edge, _) in reversed([*zip([self._edges[-1], *self._edges[:-1]], self._edges)] if self._edges else ()):
            which = X.where(X.lift(round_) < edge, before, which)
        hold(self._shown, self._comes, fold(which))
        if self._several:
            self._goes_over(round_)
        goes = self._body_goes(own.yaw, yaw, from_[0]) if self._seen_from is not None and self._stand is not None else 0.0
        turn, stands = self._standing(Turn(yaw, pitch, roll), yaw, pitch, own.yaw, goes)
        at, stands = self._kept("at", turn.x, turn.y), self._kept("stands", *stands)
        self._turn_body(Turn(yaw, pitch, roll, *at), stands, self._back_turned(own.yaw, from_[0]))
        # Shoulders that are drawn in one with a view are as they are drawn when it is seen from its own side, and turn as far as the others do.
        whole = self._body is None and self._carried_by is None and any(s.shoulders for s in self._sides)
        body, = self._kept("body", fold(self._body_turned(own.yaw) + goes)) if whole else (0.0,)
        lean, = self._kept("lean", leaning(yaw, pitch, roll))
        # Straight ahead is the middle of an eye that is seen from the front and its front edge from the side, and between them in between.
        look = self._kept("look", look[0] + AHEAD / ACROSS * X.clip(X.sin(X.lift(yaw)) / math.sin(ASLANT), -1.0, 1.0), look[1])
        late = {how: self._behind(how, own) for how in dict.fromkeys(w[2]["spring"] for v in self.views for w in v._ways.values() if w[2] is not None)}
        near = [self._kept(("near", i), *(self._nearness(row, round_) for _, row in them)) for i, them in enumerate(self._next_views)]
        doing: list[Does] = []
        for i, s in enumerate(self._sides):
            v = s.view
            turn = Turn(s.other_way(yaw) - v.form.view[0], pitch - v.form.view[1], s.other_way(roll), *s.inwards(*self._off(i, round_, lean, at)))

            def later(values: Mapping, s=s, turn=turn) -> Turn:
                (aside, up), (tilt,), by = late[values["spring"]]
                x, y = s.inwards(*by)
                return Turn(turn.yaw + s.other_way(aside), turn.pitch + up, turn.roll + s.other_way(tilt), turn.x + x, turn.y + y)

            v._unsettled = False
            does = Does(turn, (s.other_way(look[0]) - v.features.ahead / ACROSS, look[1]), blink, s.other_way(lean), fold(opens * self._tall[i]),
                        (s.other_way(stands[0]), s.other_way(body) - self._stand.turned(v.form.view[0], math) if whole and s.shoulders else s.other_way(stands[1])))
            v._as.seen_from = s.other_way(from_[0]), from_[1]
            its = {(s.own(part), s.own_shape(what)): w for (part, what), w in pose.items()}
            v._choose(its, does.blink)
            v._as.lay(does, its, later)
            doing.append(does)
        for s, much, does in zip(self._sides, near, doing):
            s.view._as.bend_features()
            s.view._as.swing(does)
            s.view._as.go(much, s.other_way(lean))
        seen = held(self._shown, self._comes)
        for n in self._where:
            at, has = None, []
            for i in range(len(self.views)):
                s = self._sides[self._nearest(n, i)]
                node = s.view._places[s.own(n)].node
                has.append(s.outwards(*(node.read("translation", k) for k in (0, 1))))
            for i in range(len(self.views)):
                there = has[i]
                for much, (o, _) in zip(near[i], self._next_views[i]):
                    there = tuple(a + much * (b - c) for a, b, c in zip(there, has[o], has[i]))
                at = there if at is None else tuple(X.where(X.eq(seen, float(i)), a, b) for a, b in zip(there, at))
            write(self._places[n].node, "translation", (*map(fold, at), 0.0))
            write(self._places[n].node, "angle", fold(lean))

    def _body_goes(self, own, yaw, round_):
        """How much farther a body is turned that is seen from so far round, under a head that is turned by its `own` turn and seen at `yaw`. Shoulders drawn with
        the views are as each has them; those that are drawn from the front alone turn as far as such a drawing can, and from behind they are as from before."""
        stand = self._stand
        return fold(-BODY * X.sin(X.lift(round_))) if self._body is not None else fold(stand.turned(yaw) - stand.turned(own))

    def _back_turned(self, own, round_):
        """How far a body drawn from behind is turned from there. A head turns so far that this is seen with its body alone, so past its own reach that goes along."""
        if self._body is None or "back" not in self._body[1]:
            return 0.0
        own = X.mod(X.lift(own) + math.pi, 2 * math.pi) - math.pi
        turned = X.sampled(X.SampledTable(-math.pi, math.pi, _goes_along(ROUND, self._stand)[:, None]), own, 0)
        back, = self._kept("back", fold(-BODY * X.sin(turned - round_)))
        return back

    def _off(self, view: int, yaw, lean, at: tuple) -> tuple:
        """How far a view is moved so that it meets the next, tilted with the head; `yaw` from -pi to pi; `at`: how far its neck carries it."""
        x, y = (self._nearness(self._meets[:, view, i], yaw) for i in (0, 1)) if np.any(self._meets[:, view]) else (0.0, 0.0)
        c, s = X.cos(lean), X.sin(lean)
        return (x + at[0], y + at[1]) if not isinstance(lean, X.Expr) and lean == 0 else (c * x - s * y + at[0], s * x + c * y + at[1])

    def _nearness(self, row: np.ndarray, yaw):
        return X.sampled(X.SampledTable(-math.pi, math.pi, row[:, None]), yaw, 0) if isinstance(yaw, X.Expr) else float(np.interp(yaw, ROUND, row))

    def _nearest_to(self, yaw: float) -> Face:
        """The view that one sees of the head turned so."""
        return self.views[int(next((v for edge, v in reversed(self._edges) if _round(yaw) >= edge), self._edges[-1][1] if self._edges else 0))]

    def _goes_over(self, yaw) -> None:
        """Which change of view the head is in, and how far that is: twice its number, and 0 to 1 from the view before it to the one after; -1 in none.
        A head that turns slowly through it goes over from the one to the other in `LASTS`, or sooner where the two are less alike (`_join`); one that is through
        in less than `QUICK` changes at once, as a drawing in a turn does: what is seen of both for a frame is a ghost there. One that stops in it shows the
        nearer view, for two paintings half and half are none."""
        is_, turned, lasts = -1.0, -1.0, LASTS
        for k, (at, *_) in enumerate(self._met):
            past = X.mod(X.lift(yaw) - at + math.pi, 2 * math.pi) - math.pi
            on = (past > -OVER) & (past < OVER)
            is_, turned = X.where(on, 2.0 * k + X.where(past < 0, 0.0, 1.0), is_), X.where(on, 2.0 * k + (past + OVER) / (2 * OVER), turned)
            lasts = X.where(on, self._last[k], lasts)
        lasts = fold(lasts)
        now, comes = self._which_change.node, self._change_comes.node
        write(comes, "value", (fold(is_), fold(turned)))
        # The first frame is where it begins and is not stepped to: the nearer view, and as far as the head is then.
        there = comes.read("value", 1)
        write(now, "value", (comes.read("value", 0), X.where(there < 0, 1.0, there - 2.0 * X.floor(there / 2) + 10)))

        def step(was, dt: float) -> tuple:
            to = comes.read("value", 1)
            first = 2.0 * X.floor(to / 2)  # the change it is in
            far, been = to - first, was.value[0] - first
            here = (been > -.01) & (been < 1.01) & (was.value[1] > 5)  # it was in it on the frame before
            quick = here & (abs(far + 10 - was.value[1]) * QUICK > dt)
            been = X.where(here, been, X.where(far < .5, 0.0, 1.0))
            goal = X.where(been < .5, X.where(far > .5 + STAYS, 1.0, 0.0), X.where(far < .5 - STAYS, 0.0, 1.0))
            been = X.where(quick, goal, been + X.clip(goal - been, -dt / lasts, dt / lasts))
            # The second number is how far the head was then, by 10 more, and 1 where it was in none.
            return X.where(to < 0, -1.0, first + X.clip(been, X.maximum(0.0, 4 * far - 3), X.minimum(1.0, 4 * far))), X.where(to < 0, 1.0, far + 10)

        now._stepped = Stepped(lambda dt: [(now, lambda was: step(was, dt))], hold=True)

    def _is_there(self, view: int) -> tuple:
        """Whether a view is there, and how much of it is."""
        now, there, much = held(self._which_change, self._change_comes), X.eq(held(self._shown, self._comes), float(view)), 1.0
        for k, (_, i, j) in enumerate(self._met):
            on = (now >= 2.0 * k) & (now <= 2.0 * k + 1)
            if view not in (i, j):
                continue
            its = X.smoothstep(now - 2.0 * k if view == j else 2.0 * k + 1 - now, over=(0, 1))
            there, much = X.where(on, its > 0, there), X.where(on, its, much)
        return there, much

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
        M, t = self._carried_by[2:]
        for s in self._sides:
            if s.view._collar is not None:
                s.view._carried_by = body, head, M @ s.M, M @ s.t + t


class _Seen(NamedTuple):
    """A view as the head has it. `M`, `t` take its coordinates to the head's; `way` is -1 where they mirror it; `at` is the side it shows; `its`: what the drawing
    is as a view (`view.Own`)."""

    view: Face
    M: np.ndarray
    t: np.ndarray
    way: int
    at: float
    its: Own | None = None

    @staticmethod
    def of(view: Face) -> "_Seen":
        M, t = place_of(view)
        way = 1 if np.linalg.det(M) > 0 else -1
        return _Seen(view, M, t, way, _round(way * view.form.view[0]))

    def own(self, name: str) -> str:
        """What the view calls a feature: a mirrored one's left eye is the head's right one."""
        side, _, rest = name.partition(" ")
        return f"{SIDES[1 - SIDES.index(side)]} {rest}" if self.way < 0 and side in SIDES else name

    def own_shape(self, what: tuple) -> tuple:
        """And a shape of one: a mirrored one's left corner of the mouth is the head's right one."""
        return (what[0], self.own(what[1])) if what[1] in CORNERS else what

    @property
    def shoulders(self) -> bool:
        """Whether some are drawn in one with it."""
        return self.view._stand is not None and self.view._stand.wide > 0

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
        return self.M @ form.at([self.known[self.own(name)]], Turn(self.way * yaw - form.view[0]))[0] + self.t

    @property
    def known(self) -> Mapping[str, np.ndarray]:
        """The places that are known of it, in its own space."""
        return self.its.known


#: The turns at which it is told how far the views are moved.
ROUND = np.linspace(-math.pi, math.pi, 361)


def _meets(seen: tuple) -> np.ndarray:
    """How far each view is moved at each of the turns `ROUND`, so that the eyes and the mouth of the one are on the whole where the other has them when they
    change places: turns x views x 2."""
    out = np.zeros((len(ROUND), len(seen), 2))
    for i, j, half in _neighbours(seen):
        a, b = seen[i], seen[j]
        both = [n for n in KNOWN[:3] if all(s.own(n) in s.view._in_sight for s in (a, b))]  # in one order, by which their mean is rounded
        if 0 < half <= APART / 2 and both:
            whole = np.mean([b.place(n, a.at + half) - a.place(n, a.at + half) for n in both], axis=0) / 2
            for k, s, way in ((i, a, 1), (j, b, -1)):  # nothing where it is seen from its own side, all of it where they change
                out[:, k] += _near(s, way, half)[:, None] * way * whole
    return out


def _neighbours(seen: tuple) -> list[tuple[int, int, float]]:
    """Which views change places, each with the next one round to positive x, and half of how far they are apart."""
    order = sorted(range(len(seen)), key=lambda i: seen[i].at)
    return [(i, j, ((seen[j].at - seen[i].at) % (2 * math.pi)) / 2) for i, j in zip(order, [*order[1:], order[0]])]


def _near(s: _Seen, way: int, half: float) -> np.ndarray:
    """How near a view is, at each of the turns `ROUND`, to changing places with the one beside it, `way` 1 to positive x: 1 where it does, and all the while that
    both are there."""
    u = np.clip((way * _round(ROUND - s.at) / max(half - OVER - .02, .5 * half) - .1) / .9, 0, 1)
    return u * u * (3 - 2 * u)


def _join(seen: tuple, meets: np.ndarray, mirrors: Mapping[int, int]) -> tuple[list, list, list]:
    """Has each view go toward those beside it where they change places (`meets`). Gives for each view how much of the way it goes to each of them, at each of
    the turns `ROUND`; the changes that are met, at which turn, and from which view to which; and how long each takes. `mirrors`: which views are the mirror pictures
    of which."""
    changes, lasts, made, outlines = [], [], {}, {}
    beside: list[list[tuple]] = [[] for _ in seen]
    # What is found for two views holds for their mirror pictures.
    for i, j, half in sorted(_neighbours(seen), key=lambda n: (n[0] in mirrors) + (n[1] in mirrors)):
        if not 2 * OVER < half <= APART / 2:
            continue
        yaw = seen[i].at + half
        a, b = (mirrors[j], mirrors[i]) if i in mirrors and j in mirrors else (i, j)
        if (a, b) not in made:
            made[a, b] = _towards(seen, a, b, yaw, meets)
        ways, alone = made[a, b]
        for k, other, way in ((i, j, 1), (j, i, -1)):
            first = k == i if (a, b) == (i, j) else k != i
            turns = tuple(_turned(seen[n], yaw, _whole(meets, n, yaw)) for n in (k, other))
            beside[k].append((list(made).index((a, b)), first, other, turns, ways[first], _near(seen[k], way, half) / 2))
        changes.append((_round(yaw), i, j))
        lasts.append(LASTS * (1 - .75 * min(alone / ALONE, 1.0)))
    for s, them in zip(seen, beside):
        them.sort(key=lambda b: b[:2])  # as in its mirror picture
        Mi = np.linalg.inv(s.M)
        s.view._as.goes_toward([Beside(k, Mi @ seen[k].M, Mi @ (seen[k].t - s.t), s.way != seen[k].way, ways, turns) for *_, k, turns, ways, _ in them], outlines)
    return [[(k, much) for _, _, k, *_, much in them] for them in beside], changes, lasts


def _towards(seen: tuple, i: int, j: int, yaw: float, meets: np.ndarray) -> tuple[dict[bool, dict], float]:
    """How the drawings of two views go toward each other that change places at `yaw`: of the first (True) and the second, for each of its ways of bending a
    `Toward` and by whose values that is (`view.Beside`); and how much of the two is seen of one alone, as a share."""
    lies = {k: {how: _lies(seen[k], how, yaw, _whole(meets, k, yaw)) for how, art in seen[k].view._as.art.items() if art} for k in (i, j)}
    shown = {k: _shown(seen[k].view) for k in (i, j)}
    marks = [tuple(seen[k].place(n, yaw) + _whole(meets, k, yaw) for k in (i, j)) for n in KNOWN
             if all(s.own(n) in s.known and (not n.endswith("eye") or s.own(n) in s.view._in_sight) for s in (seen[i], seen[j]))]
    out: dict = {True: {}, False: {}}
    ears = {i: _far_ear(seen[i], 1), j: _far_ear(seen[j], -1)}
    seen_ = lambda k, what, p: p if ears[k] is None or what != "head" else p.but(ears[k].flat)  # noqa: E731
    # The inside of the hair, which nobody drew, is larger than some hair, and goes with all of that.
    paths = {k: {what: [(how, n, (lies[k][how], h, shape)) for how in lies[k] if _part(how) == what for n, (h, shape, *_) in enumerate(seen[k].view._as.art[how])
                        if not seen[k].view._inside(h)] for what in ("head", "hair")} for k in (i, j)}
    skins = {k: _skin(paths[k]["head"]) for k in (i, j)}
    # What lies as far out as hair and is nothing but ears has no shape of its own on which they would lie.
    base = {k: {"head": True, "hair": not _are_ears(paths[k], skins[k], seen[k].view.form)} for k in (i, j)}
    twins = {k: {what: pairs(*([p for *_, p in paths[n][what]] for n in (k, other)), LIKE * float(seen[k].view.form.radii[0]), (base[k][what], base[other][what])) for what in paths[k]}
             for k, other in ((i, j), (j, i))}
    # An ear on the far side goes in behind the cheek, however far over the head it lies.
    aside = {k: {what: [] if skins[k] is None else _ears_there(ears[k], paths[k], what, twins[k][what], skins[k]) for what in paths[k]} for k in (i, j)}
    # What both draw by itself goes from the one to the other by itself, and the rest is laid on the rest without it.
    own = {id(paths[k][what][n][2][1]) for k in twins for what, them in twins[k].items() for n in (*them, *aside[k][what])}
    parts = {k: {what: [(lies[k][how], seen_(k, what, p)) for how, p in shown[k] if _part(how) == what and id(p.h) not in own] for what in PARTS} for k in (i, j)}
    both = [what for what in PARTS if parts[i][what] and parts[j][what]]
    if (nose := _nose(seen, lies, parts, i, j)) is not None:
        marks.append(nose)
    founds = {what: met(parts[i][what], parts[j][what], marks if what == "head" else ()) if what in both else None for what in PARTS}
    if founds["hair"] is None and twins[i]["hair"]:  # all that both have so far out goes by itself, on the head
        founds["hair"] = founds["head"]
    for what, found in founds.items():
        for k, other, way in ((i, j, 1), (j, i, -1)):
            for how in (h for h in lies[k] if _part(h) == what):
                about = np.concatenate([shape.points for _, shape, *_ in seen[k].view._as.art[how]])
                if found is not None:
                    its = min((h for h in lies[other] if _part(h) == what), key=lambda h: (h[2] == "body", abs(h[0] - how[0]), (h[2] is None) != (how[2] is None)))
                    out[k == i][how] = toward(lies[k][how], lies[other][its], found, way, about, ears[k] if what == "head" else None), ((True, its),)
                elif what == "behind":  # it goes out of sight behind what there is of the other
                    whole = met(*([*parts[n]["behind"], *parts[n]["head"], *parts[n]["hair"]] for n in (i, j)), outline=True)
                    before = [(parts[other][p], founds[p]) for p in ("head", "hair") if founds[p] is not None]
                    hidden = out_of_sight(parts[k][what], whole, before, way) if before else None
                    out[k == i][how] = toward(lies[k][how], lies[k][how], whole, way, about, within=hidden), ((False, how),)
                elif what == "hair" and (head := founds["head"]) is not None:  # nobody drew any on the other, and it goes back into the outline of both heads
                    those = [(lies[k][how], p) for h, p in shown[k] if h == how]
                    whole = any(p.use is not None for _, p in those)  # what has a picture in it goes as one, else each path by itself
                    hidden = drawn_back(head.half(painted(those), way), head.laid.outline) if whole else None
                    on = [_skin_of(lies[n]) for n in (k, other)]
                    roots = [lies[n][h] for n, h in zip((k, other), on)]
                    out[k == i][how] = goes, _ = returning(lies[k][how], roots, head, way, about, hidden), ((False, how), (False, on[0]), (True, on[1]))
                    if not whole:
                        back([(lies[k][how], h, shape) for h, shape, *_ in seen[k].view._as.art[how]], goes, roots, head, way)
    # What is stiff goes over whole into the same of the other, or with the head where that has none.
    stiff = {k: {how: np.concatenate([lies[k][how].there(shape.points) for _, shape, *_ in seen[k].view._as.art[how]]) for how in lies[k] if _part(how) == "stiff"} for k in (i, j)}
    same = whole_pairs(*([(at, looks(seen[k].view._as.art[how][large([(None, h, shape) for h, shape, *_ in seen[k].view._as.art[how]])][0])) for how, at in stiff[k].items()] for k in (i, j)),
                       LIKE * float(seen[i].view.form.radii[0]))
    likes = {i: {[*stiff[i]][a]: [*stiff[j]][b] for a, b in same}, j: {[*stiff[j]][b]: [*stiff[i]][a] for a, b in same}}
    for k, other, way in ((i, j, 1), (j, i, -1)):
        for how, at in stiff[k].items():
            about = np.concatenate([shape.points for _, shape, *_ in seen[k].view._as.art[how]])
            if (its := likes[k].get(how)) is not None:
                out[k == i][how] = toward(lies[k][how], lies[other][its], Whole(at, stiff[other][its], (about, np.concatenate([shape.points for _, shape, *_ in seen[other].view._as.art[its]]))), way, about), ((True, its),)
            else:
                head = founds["head"]
                out[k == i][how] = toward(lies[k][how], lies[k][how], Whole(at, by=None if head is None else lambda p: head.half(p, way)), way, about), ((False, how),)  # noqa: B023
    puts: dict = {}
    for what in (w for w in ("head", "hair") if founds[w] is not None):
        edges = [founds[w] for w in (("head",) if what == "head" else ("head", "hair")) if founds[w] is not None]
        for k, other, way in ((i, j, 1), (j, i, -1)):
            for n, (own, its, _) in twins[k][what].items():
                how, nth, (lie, *_) = paths[k][what][n]
                goes, ((_, there),) = out[k == i][how]
                by = nth, lie, lies[other][there], *own.onto(its)
                goes.put(*by)
                puts[k, (how, nth)] = goes, *by
            for n, by in onto([p for *_, p in paths[k][what]], {*twins[k][what], *aside[k][what]}, founds[what], way, edges, DRAWN * float(seen[k].view.form.radii[0]), what == "hair", base[k][what]).items():
                how, nth, _ = paths[k][what][n]
                out[k == i][how][0].alone[nth] = by
                if what == "hair":
                    out[k == i][how][0].goes.add(nth)
    if (head := founds["head"]) is not None:
        for k, other, way in ((i, j, 1), (j, i, -1)):
            for how, nth, (lie, _, shape) in (paths[k][what][n] for what, them in aside[k].items() for n in them):
                (_, _, (on, *_)), (goes, ((_, there), *_)) = paths[k]["head"][skins[k]], out[k == i][how]
                behind = on.there(ears[k].flat(shape.points))
                if (like := twins[k]["head"].get(skins[k])) is not None:  # the skin goes by itself, and its edge with it
                    to = Along((mine := like[0]).line, (mine.line + mine.along(like[1])[0]) / 2)(behind)
                else:
                    to = nearest(head.laid.outline, head.half(behind, way))
                goes.comes(nth, shape.points, lie, lies[other].get(there), to, head, way)  # a `Returning` has none of the other's
    # What lies behind the cheek in the one and before it in the other comes out from behind it.
    if both := [((i, paths[i][what][n][:2]), (j, paths[j][what][m][:2])) for what, them in twins[i].items() for n, (*_, m) in them.items()]:
        alike, order = {key: n for n, pair in enumerate(both) for key in pair}, {i: [], j: []}
        for k in (i, j):
            for how, p in shown[k]:
                art, (goes, *_) = seen[k].view._as.art[how], out[k == i].get(how, (None,))
                nth = next(n for n, (h, *_) in enumerate(art) if h is p.h)
                if goes is None or nth not in goes.goes:  # it is gone there
                    under = nth < large([(None, h, shape) for h, shape, *_ in art])
                    order[k].append(((how, nth), drawn(p.h, p.shape, lies[k][how], alike.get((k, (how, nth)), _part(how)), goes, under, nth)))
        uncovers(order, both, puts)
    return out, max((founds[w].apart[0] for w in ("head", "hair") if founds[w] is not None), default=0.0)


#: What of a view is laid on the same of another.
PARTS = "head", "hair", "behind"
#: Places of a face that are known to be the same in both.
KNOWN = "right eye", "left eye", "mouth", "right corner", "left corner", "chin"


#: How near the edge of the face, in halves of its width, what is drawn on the skin is that comes to lie in it where the next view has nothing like it.
DRAWN = .25
#: How far from one another, in the same, two drawings of one part of a head may be where the views change, an ear, a lock.
LIKE = .5


def _nose(seen: tuple, lies: dict, parts: dict, i: int, j: int) -> tuple | None:
    """Where the tip of the nose is in the one and in the other: before a cheek, or standing out from the edge of the face, which nobody would find to be the same."""
    skin, out = (1.0, False, None), []
    for k in (i, j):
        view = seen[k].view
        at = view.form.at([seen[k].known["nose"]])[0] if "nose" in seen[k].known else None
        if at is None and skin in lies[k] and abs(math.sin(seen[k].at)) > math.sin(ASLANT):
            at = _tip(seen[k], [p for _, p in parts[k]["head"]])
        if at is None or skin not in lies[k]:
            return None
        out.append(lies[k][skin].there(np.array([at]))[0])
    return tuple(out)


def _tip(s: _Seen, painted: Sequence[Painted]) -> np.ndarray | None:
    """The tip of a nose at the edge of the face: what is painted farthest out between the eye and the mouth. Of two eyes the near one counts."""
    view = s.view
    near = SIDES[1] if math.sin(view.form.view[0]) > 0 else SIDES[0]
    eye = next((n for n in (f"{near} eye", *(f"{side} eye" for side in SIDES)) if n in view._in_sight), None)
    if eye is None or "mouth" not in s.known:
        return None
    (_, high), (_, low) = view.form.at([s.known[eye], s.known["mouth"]])
    x, end = float(view.form.centre[0]), float(view.form.centre[0] + math.copysign(2 * view.form.radii[0], math.sin(view.form.view[0])))
    far = lambda y: float(np.max(np.flatnonzero(np.max([p.row(np.array([x, y]), end) for p in painted], axis=0) > .5), initial=0))  # noqa: E731
    out = {far(y): y for y in np.linspace(low, high, 23)}
    return np.array([x + (end - x) * max(out) / 60, out[max(out)]])


def _skin_of(lies: Mapping[tuple, Lies]) -> tuple:
    """In which way what lies on the head itself is bent."""
    return min((h for h in lies if _part(h) == "head"), key=lambda h: (h[2] == "body", abs(h[0] - 1), h[2] is not None))


def _skin(them: Sequence) -> int | None:
    """Which of the drawings on a head is that of its skin: the largest on the head itself. Hair that lies close may be larger."""
    own = [n for n, (how, *_) in enumerate(them) if how == (1.0, False, None)]
    return own[large([them[n][2] for n in own])] if own else None


def _are_ears(paths: Mapping[str, Sequence], skin: int | None, form: Form) -> bool:
    """Whether the largest of what lies as far out as hair may be an ear."""
    if not (them := [(how[0], h, shape) for how, _, (_, h, shape) in paths["hair"]]) or skin is None:
        return False
    return bool(may_be_ears([max(them, key=lambda a: float(np.prod(np.ptp(a[2].points, axis=0))))], paths["head"][skin][2][1], form))


def _ears_there(ear, paths: Mapping[str, Sequence], what: str, both: Mapping, skin: int) -> list[int]:
    """Which of the drawings of a view, of those that the next one has nothing like, are the `ear` that goes out of sight there: over the skin, or as far out as its hair, and what is
    drawn on that. An ear under the head's own drawing goes in behind it whole (`edge.Ear.out`)."""
    if ear is None:
        return []
    them = [n for n, (_, _, (_, _, shape)) in enumerate(paths[what]) if n not in both and (what == "hair" or n > skin) and ear.holds(shape.points)]
    if what == "hair":
        box = {n: np.r_[(p := paths[what][n][2][2].points).min(0), -p.max(0)] for n in them}
        ears = [n for n in them if fair(paths[what][n][2][1], paths["head"][skin][2][1])]
        them = [n for n in them if any((box[n] >= box[m]).all() for m in ears)]
    return them


def _far_ear(s: _Seen, way: int):
    """The ear that goes out of sight behind the cheek as the head turns on, `way` 1 to positive x; None where a view has none there."""
    return None if s.its.edge is None else s.its.edge.ears.get(way * s.way)


def _part(how: tuple) -> str:
    return "stiff" if isinstance(how[2], tuple) else "behind" if how[1] else "hair" if how[0] > NEAR else "head"


def _shown(view: Face) -> list[tuple]:
    """What is drawn of a view, back to front, each with its way of bending; but for the inside of its hair, which nobody drew."""
    of = {id(h): (how, shape) for how, them in view._as.art.items() for h, shape, *_ in them}
    return [(of[id(h)][0], Painted(h, of[id(h)][1])) for h in view.get_family() if id(h) in of and not view._inside(h)]


def _whole(meets: np.ndarray, view: int, yaw: float) -> np.ndarray:
    """How far a view is moved where it changes places with another at `yaw`."""
    return np.array([np.interp(_round(yaw), ROUND, meets[:, view, k]) for k in (0, 1)])


def _turned(s: _Seen, yaw: float, off: np.ndarray) -> Turn:
    """How a view is turned, and moved, in the head that is turned so."""
    return Turn(_round(s.way * yaw - s.view.form.view[0]), 0.0, 0.0, *s.inwards(*off))


def _lies(s: _Seen, how: tuple, yaw: float, off: np.ndarray) -> Lies:
    """How a drawing of a view lies in the head that is turned so."""
    (way, _, late), turn = s.view._as.ways[how], _turned(s, yaw, off)
    if isinstance(way, UnderJaw) or how[2] == "body":
        _, upper, round_ = s.view._stand.poses(0.0, 0.0, 0.0)
        below = upper, (s.view._collar_now(np), round_)
        pose = below if how[2] == "body" else ((turn, (0.0, 0.0)), below)
    else:
        pose = (turn, turn) if late is not None else turn, (0.0, 0.0)
    return Lies(way, way.moved(*pose), s.M, s.t)


def _edges(seen: tuple) -> list[tuple[float, float]]:
    """The turns from which on each view is the nearest, from -pi on, and which it is."""
    order = sorted(range(len(seen)), key=lambda i: seen[i].at)
    return sorted((_round(seen[i].at + ((seen[j].at - seen[i].at) % (2 * math.pi)) / 2), float(j)) for i, j in zip(order, [*order[1:], order[0]]) if i != j)


def _goes_along(yaw: np.ndarray, stand: Stand) -> np.ndarray:
    """How far the body is turned under a head that turns all the way by itself: as a neck has it (`Stand.turned`), and with the head from where no neck does."""
    much = np.clip((np.abs(yaw) - 1.3) / .8, 0, 1)
    much = much * much * (3 - 2 * much)
    return stand.turned(yaw, np) * (1 - much) + yaw * much


def _within(yaw: np.ndarray, least: float, most: float) -> np.ndarray:
    """The turns of a head whose drawings go from `least` to `most`: as far as they go, there it stays, and on the last way behind it goes on to the other end."""
    middle, back = (least + most) / 2, .8 * math.pi
    behind = np.clip((np.abs(yaw) - back) / (math.pi - back), 0, 1)
    return np.clip(yaw, least, most) + (middle - np.clip(yaw, least, most)) * behind * behind * (3 - 2 * behind)


def _round(a):
    """An angle from -pi to pi."""
    return (a + math.pi) % (2 * math.pi) - math.pi


def _neck(view: Face) -> np.ndarray:
    M, t = place_of(view)
    return M @ view.form.neck + t


def _mirrored(views) -> list[int]:
    """The views that are drawn from a side where no other is across from them."""
    at = [_Seen.of(v).at for v in views]
    return [i for i, a in enumerate(at) if abs(math.sin(a)) > math.sin(STRAIGHT) and all(abs(_round(-a - b)) > HOLDS for b in at)]


def _mirrors(views, neck: np.ndarray) -> list[Face]:
    """The mirror pictures of the views."""
    from palladion.mobject.plain_reads import deepcopy_at_line

    return [deepcopy_at_line(v, {}, own=True).flip(about_point=(*neck, 0.0)) for v in views]


def _check(views, body, back) -> None:
    if not views:
        raise ValueError("a head has one view at least: `P.Head(front, quarter, side)`, each a `P.Face`")
    if back is not None and body is None:
        raise ValueError("back: the same neck and shoulders as `body`, drawn from behind: `P.Head(front, side, behind, body=bust, back=from_behind, collar=...)`")
    if odd := next((v for v in views if not isinstance(v, Face)), None):
        raise TypeError(f"a head is made of `P.Face`s, one for each side it is drawn from, not of {odd!r}")
    own = {part: tuple(n for n in dict.fromkeys(n for v in views for n in v.features.drawings[part]) if any(n in v._own_marks.get(part, ()) for v in views)) for v in views for part in v._own_marks}
    for i, v in enumerate(views):
        v.features.wear({part: names for part, names in own.items() if part in v._own_marks}, also=own)
        v._alone()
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
