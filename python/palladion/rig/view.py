"""A drawing (`head.Face`) as one view of a head (`turnaround.Head`), which goes toward the views beside it as the head turns to where they change places.

What there is of a view beside its drawing is of three kinds, each made of the one before it, from a head that has all of its drawings:

- **Of the drawing alone** (`Own`): its edge, the way its skin bends for that, where its features sit on it, a mouth that is open from the side. Its mirror picture has
  the same.
- **Of two that change places** (`Beside`, with `meets.Toward` and `ending.Ending`): how the one goes toward the other.
- **Of the whole head**: which of them shows, and how the one goes over into the other (`turnaround.Head`), and the outlines, each kept once (`Kept`).

`View` bends the drawing's paths by the first two. **Nothing of that is written into the drawing**, which keeps what it was before: so a copy of it that comes out of
the head is let go (`View.undo`) and is as it was drawn, whatever head it goes into then."""

from __future__ import annotations

import functools
import math
import weakref
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.mobject.vmobject import VMobject
from palladion.timeline.presence import _read_targets

from .bend import Bendable, widths_cut
from .edge import Edge
from .ending import CAME, ENDS, Ending, ended, ending
from .face import LOWER, OPENING, OPENS, Run
from .form import Form, Turn, _none
from .head import MOST, POSES, Does, Face, _line, _ring
from .meets import Returning, in_order, rows
from .neck import UnderJaw
from .parts import Bent, bend
from .reads import Pair, both, now, write
from .sheet import Sheet
from .skeleton import SIDES
from .skin import Added, Jaw, Pull, Swung, Together

_V = fb.PathVerb
#: How fast an eye on the far side gets narrower on the way to a view from the side, half of which has none of it.
NARROWS = 2.4
#: From where on a lock that goes back to its root is gone, `near` being .5 where the two views change.
GONE = .4
#: How far aside of the chin the jaw goes along as the mouth opens, in halves of the head's width.
JAWS = .75
#: Where the jaw hangs of a head seen from the side: behind the middle of its form, in halves of the width, and over the mouth, in halves of the height.
HINGE = .12, .40
#: Light looks at a drawing as flat, and by a near lamp each view of a head would be lit from elsewhere. So the lamp shines on a place as deep in front of the
#: head's middle as its face lies on the whole, a share of the form's depth, and from this much farther off, by a reach as much larger (`light._turn_lamps`).
DEEP, FARTHER = .6, 2.0
#: How high a mouth is, seen from the side, at the most: a share of the way from it down to the chin (`face.Features.high`).
HIGH = .45
#: The line of the skin along open lips, as a piece of the mouth.
CUT = "along the lips"
#: How much of what an opening goes on past the edge of the face its line does, for skin that lies farther out there, a nose or a chin.
PAST = .05
THERE = " there"
#: Turned by this many radians a brow is still before the edge of the face, and how gradually it is held there, in halves of the head's width.
HELD, SOFT = .5, .04
#: The first of the values by which the skin on the head itself goes that are those of an open mouth (`Own.opening`), after the form's own.
OPENED = 5


class Own:
    """What a drawing is as a view, by itself. It is worked out from the drawing and never changes: the mirror picture has the same, and so have copies of the head.

    `edge`: of what is drawn on the head itself, None where nothing is; `way`: how that is bent, and `shapes`, how each of its paths is cut for it; `opening`: what of
    this moves the skin as the mouth opens; `middle`, `known`: the drawing's, in the head's space, and how much deeper each is as it comes round to us (`Form.at`);
    `sits`: how far each feature is from the form, for it lies on the head as it is drawn; `pieces`: of each feature, by the place each has among the drawing's, its
    verbs, its matrix, its points at rest and its name."""

    def __init__(self, face: Face, alone: bool = False):
        self.form, how, stand = face.form, face._on_skin, face._stand
        self.edge, self.sits = None, {}
        self.middle, self.known = ({n: np.r_[p, 0] for n, p in them.items()} for them in (face._middle, face._known))
        skin, drawings = face._art.get(how, []), {}
        for h, _, M, t, drawn in skin:
            if not face._inside(h):
                drawings.setdefault(drawn.part, []).append((h, drawn, M, t))
        # All of a drawing counts or nothing, as all of it goes one way.
        if them := [a for of in drawings.values() if stand is None or not face._is_body(np.concatenate([drawn.points for _, drawn, *_ in of])) for a in of]:
            self.edge = Edge(them, self.form, [(h, drawn, M, t) for h, _, M, t, drawn in face._hair()] if alone else ())
            self._sit(face._shows, edged := self.form.edged(self.edge.deep))
        else:
            edged = self.form.edged(lambda q: np.broadcast_to((1.0, 0.0), (len(q), 2)))
        self.opening = self._opening(face)
        way = Added(edged, self.opening)
        self.way = stand.under(way, face._lowest) if isinstance(face._ways[how][0], UnderJaw) else way
        self.shapes = face._cut([drawn for *_, drawn in skin], self.way, self.poses(face, how)) if skin else []
        self.pieces = {whose: [(k, verbs, matrix, rest, name) for k, (_, verbs, matrix, rest, name) in enumerate(them)] for whose, them in face._pieces.items()}
        for whose in (w for w in self.pieces if w.endswith("brow") and w in self.sits):
            self.pieces[whose] = [(k, verbs, np.c_[self.held(whose, matrix[:, :3]), matrix[:, 3:]], rest, name) for k, verbs, matrix, rest, name in self.pieces[whose]]

    def held(self, whose: str, places: np.ndarray) -> np.ndarray:
        """Places of a feature in the head's own space, none so deep that it would stand past the edge of the face when that is turned by `HELD`. A brow is long, and
        its end near the edge lies on the head as that does; as it is drawn nothing of it is seen to go."""
        if whose not in self.sits or not whose.endswith("brow"):
            return places
        towards, a = np.cross(*self.form._rest), float(self.form.radii[0])
        deep, most = (places + self.sits[whose][:3]) @ towards, self.edge.deep(np.array(self.form.at(places), float))[:, 2] / math.tan(HELD)
        return places + np.outer((most - deep - np.hypot(most - deep, SOFT * a)) / 2, towards)

    def _sit(self, shows: set[str], drawn: Form) -> None:
        """Has each feature, and each place that is known, go as the skin does that it lies on: near the edge it has little depth. An eye and its brow have
        more, as on a round head, or a far eye went no nearer to the edge as the head turns away."""
        rounder = self.form.edged(lambda q: np.stack([s := np.clip(drawn.edge(q)[:, 0], 0, 1) ** .5, drawn.edge(q)[:, 1] / (1 + s)], 1))
        rest = {n: self.form.at([p])[0] for n, p in self.known.items() if n in shows or not n.endswith("eye")}
        rest |= {n: rest["mouth"] for n in rest if n.endswith("corner")} | {n.replace("eye", "brow"): p for n, p in rest.items() if n.endswith("eye")}
        self.sits = {n: (rounder if n.endswith(("eye", "brow")) else drawn).lower(at) for n, at in rest.items()}
        self.middle, self.known = ({n: p + self.sits.get(n, 0.0) for n, p in them.items()} for them in (self.middle, self.known))

    def _opening(self, face: Face):
        """What moves the skin as the mouth opens: its chin, and seen from the side the lips and the jaw."""
        lips, (a, b), x0 = face._lips, map(float, self.form.radii[:2]), float(self.form.centre[0])
        if lips is None:
            return Pull(face._chin, (JAWS * a, .42 * a))
        x, y = lips[-1]
        return Jaw(lips, (x0 - math.copysign(HINGE[0] * a, x - lips[0, 0]), y + HINGE[1] * b), face.features.high)

    def poses(self, face: Face, how: tuple) -> list[tuple]:
        """How what is laid on the face in the way `how` is at the `POSES`, with its mouth shut and open."""
        b = float(self.form.radii[1])
        jaws = (Swung(0.0, -.1 * b * open_, (0.0, -.2 * b * open_), (0.0, .03 * b * open_)) for open_ in (0, 0, 0, 1, 1, 1))
        return [face._pose(how, turn, jaw)[0] for turn, jaw in zip(POSES, jaws)]


class Kept:
    """The outlines that draw the features of a head, each kept once: by which of them it is the net is known that is under it, in the head's mirror pictures and in
    its copies, which have these in common. What is under one name in two views is the same or another, as each is drawn and as it ends beside its neighbours."""

    def __init__(self):
        self._of: dict[tuple, list[np.ndarray]] = {}

    def one(self, name: tuple, outline: np.ndarray) -> np.ndarray:
        them = self._of.setdefault(name, [])
        if (same := next((o for o in them if np.array_equal(o, outline)), None)) is None:
            them.append(same := outline)
        return same


class Beside(NamedTuple):
    """A view beside another in a head, the `nth`: `M`, `t` take its places to that one's; `swapped`: its left is that one's right. `toward`: for each way in which
    something is laid on that one the `meets.Toward` by which it goes to this one, or `meets.Returning`, and by the values of which ways that is, whether those are
    this one's, and by which name. `turns`: how
    that one and this are turned where the two change."""

    nth: int
    M: np.ndarray
    t: np.ndarray
    swapped: bool
    toward: Mapping[tuple, tuple]
    turns: tuple[Turn, Turn]

    def called(self, name: str) -> str:
        """What this view calls a feature of the other."""
        side, _, rest = name.partition(" ")
        return f"{SIDES[1 - SIDES.index(side)]} {rest}" if self.swapped and side in SIDES else name


class View:
    """What the `face` is and does as the view of a `head` that it is. It is there from when the head is made, and goes with the face in a copy of all of that."""

    _WITH_ITS_HANDLE = True  # a copy of the face has one of its own (`copying`)

    def __init__(self, face: Face, own: Own, kept: Kept, head):
        self.face, self.own, self.kept, self.skin = face, own, kept, face._on_skin
        self.head = None if head is None else weakref.ref(head)  # None for a drawing that is a head by itself
        self.trackers: list[ValueTracker] = []  # the values that the face has as this alone
        self.bending: list[VMobject] = []  # and the paths
        had = face._ways[self.skin][1]  # the values of its form, and those that its edge and its mouth take besides
        self.ways = {**face._ways, self.skin: (own.way, [*had, *(self._value(Pair()) for _ in range(len(own.way) - len(had)))][:len(own.way)], None)}
        self.poses = {how: own.poses(face, how) for how in self.ways}
        self.art = {how: [(h, shape, M, t) for h, shape, M, t, _ in them] for how, them in face._art.items()}
        if self.skin in self.art:
            self.art[self.skin] = [(h, shape, M, t) for (h, _, M, t), shape in zip(self.art[self.skin], own.shapes, strict=True)]
        self.pieces = {whose: [(face._pieces[whose][k][0], *piece) for k, *piece in them] for whose, them in own.pieces.items()}
        self.beside: tuple[Beside, ...] = ()
        self.endings: dict[int, Ending] = {}
        self.by_side: dict[tuple, Pair] = {}
        self.live: dict[str, list[int]] = {}  # the values of each feature that anything moves
        self.bent_as: dict[str, tuple] = {}  # what each feature was last bent by
        self.comes: dict[str, tuple] = {}  # where each comes to in all that it does
        self.swings: tuple | None = None  # by which the skin goes with the lips (`swing`)
        self.turned = Turn()  # how it stands against how it was drawn
        self.seen_from = 0.0, 0.0  # how far round and over the head the camera is that sees it so: the light stays in the world
        self.clip = self.cut = None  # what the skin is seen in where it ends before open lips, and its line where they cut it (`_line_cut`)
        self.hidden: list[tuple[VMobject, bool]] = []  # the locks that are gone where it changes, and whether nothing else is said of when each is there
        face._as = self

    def undo(self) -> None:
        """Lets the drawing go, which is as it was before it was a view."""
        face, its = self.face, {id(t) for t in self.trackers}
        face._as = None
        for h, always in self.hidden:
            if isinstance(h.visible, X.Expr) and any(id(r.node) in {id(t.node) for t in self.trackers} for r in _read_targets([h.visible])):
                h.visible = True if always else h.visible.args[0]
        if self.clip is not None:
            face._skin.set_clip(None)
        if self.cut is not None:
            face._skin.remove(self.cut)
            face._skin.node.isolate = False
        face.trackers = tuple(t for t in face.trackers if id(t) not in its)
        them, face._art = face._art, {}
        for how, paths in them.items():
            for h, shape, M, t, drawn in paths:
                self._widen(h, shape, M, t, drawn)
                face._bends(h, how, shape, M, t, drawn)
        face._unsettled = True

    def takes(self, there: Mapping[tuple, int]) -> None:
        """Has what was laid on the face since go along, in the middle of a film: the edge stays where it is. `there`: how many paths of each way of bending there were."""
        face = self.face
        for how, them in face._art.items():
            if how != self.skin:
                self.ways[how] = face._ways[how]
            if how not in self.poses:
                self.poses[how] = self.own.poses(face, how)
            new = them[there.get(how, 0):]
            cut = face._cut([drawn for *_, drawn in new], self.own.way, self.poses[how]) if new and how == self.skin else [shape for _, shape, *_ in new]
            for (h, _, M, t, drawn), shape in zip(new, cut, strict=True):
                self.art.setdefault(how, []).append((h, shape, M, t))
                if how == self.skin:
                    self._widen(h, shape, M, t, drawn)
                    bend(h, Bent(face, ("art", how), M, t), shape, shape.weights, [(v.node.read("value", 0), v.node.read("value", 1)) for v in self.ways[how][1]])

    def _widen(self, h: VMobject, shape: Bendable, M: np.ndarray, t: np.ndarray, drawn) -> None:
        """A line whose width differs has it where the outline is cut now."""
        if drawn.widths is not None and h.node.widths is not None:
            h.node.widths = widths_cut(drawn.verbs, (drawn.points - t) @ np.linalg.inv(M).T, drawn.widths, shape)

    def _value(self, value: ValueTracker) -> ValueTracker:
        self.trackers.append(self.face._own(value))
        return value

    @property
    def tall(self) -> float:
        """How high the mouth opens of a head of this one drawing, by how high it does as drawn. From the side it is not seen how wide a mouth is, and there is only the
        chin below it."""
        if self.face._lips is None:
            return 1.0
        mouth, chin = (float(self.own.middle[n][1]) for n in ("mouth", "chin"))
        return min(1.0, HIGH * (mouth - chin) / self.features.high)

    @property
    def features(self):
        return self.face.features

    @property
    def form(self) -> Form:
        return self.face.form

    # -- toward the views beside it ----------------------------------------------------------
    def next(self, side: int) -> "View":
        """The view beside it there."""
        return self.head().views[self.beside[side].nth]._as

    def goes_toward(self, beside: Sequence[Beside], made: dict) -> None:
        """Has what is laid on it go toward the views beside it. `made` keeps the outlines there are: its mirror picture goes the same ways."""
        self.beside = tuple(beside)
        for k, b in enumerate(self.beside):
            (left, comes), its = self.opens_by(k), self.next(k)
            opened = slice(OPENED, OPENED + len(its.own.opening)), comes
            if self.skin in b.toward:
                b.toward[self.skin][0].opened = opened
            for goes, by in b.toward.values():
                if isinstance(goes, Returning) and by[1:] == ((False, self.skin), (True, its.skin)):  # it lies on the skin, as much as that has of an open mouth then
                    goes.mine.opened, goes.its.opened = (self._opened, 2 - left), opened
        for how, them in self.art.items():
            towards = [b.toward[how][0] for b in self.beside if how in b.toward]
            if not towards and how != self.skin:
                continue
            values = [(v.node.read("value", 0), v.node.read("value", 1)) for v in self.bending_by(how)[1]]
            head = max(range(len(them)), key=lambda i: float(np.prod(np.ptp(them[i][1].points, axis=0))), default=0)  # what lies under it goes behind it
            for i, (h, shape, M, t) in enumerate(them):
                key = how, i, id(shape), *map(id, towards)
                if key not in made:
                    made[key] = np.concatenate([shape.weights, *(w.rows(shape.verbs, shape.points, i < head, i) for w in towards)], axis=1), []
                columns, outline = made[key]
                if how == self.skin:
                    self._widen(h, shape, M, t, self.face._art[how][i][4])
                bend(h, Bent(self.face, ("art", how), M, t), shape, columns, values)
                if outline:  # one net lies under both
                    h.node.terms = tuple((m, v) for m, (_, v) in zip(outline, h.node.terms))
                outline[:] = [m for m, _ in h.node.terms]
                goes = [self._part_of("much", k, 0).node.read("value", 0) < GONE for k, b in enumerate(self.beside) if how in b.toward and i in b.toward[how][0].goes]
                if goes and h.visible is not False:  # its line would be a thorn at the last
                    there = goes[0] if len(goes) == 1 else goes[0] & goes[1]
                    self.hidden.append((h, h.visible is True))
                    h.visible = there if h.visible is True else h.visible & there
        if self.features.opens is None and "mouth" in self.pieces:
            self._ends_before([ending(self, k) for k in range(len(self.beside)) if self.next(k).features.opens is not None])
        elif self.features.opens is not None:
            self._line_cut(OPENS)

    def _ends_before(self, openings: Sequence[Ending]) -> None:
        """Has the skin end before open lips on the way to a view from the side."""
        if not openings:
            return
        self.endings = {e.side: e for e in openings}
        verbs, rest = ended(self.form, openings)
        h, four = VMobject(fill_color="#000000", fill_opacity=1, stroke_width=0), _four(verbs)
        begins = 4 * np.cumsum(verbs == _V.CubicTo)[verbs == _V.MoveTo]
        self.face._skin.set_clip(h)
        h._set_points(np.c_[rest[four], np.zeros(len(four))], breaks=tuple(map(int, begins[1:])))  # in the coordinates of what it is in, turned or not
        self.clip = h
        self.pieces["mouth"].append((h, verbs, None, rest, ENDS))
        self.bending.append(h)
        self._line_cut(ENDS)

    def _line_cut(self, name: str) -> None:
        """The line round the skin goes on where the open lips cut it: `name`, the piece of the mouth it is seen in."""
        if not (skin := self.art.get(self.skin)):
            return
        line = _line(max(skin, key=lambda a: float(np.prod(np.ptp(a[1].points, axis=0))))[0])
        if line is None:
            return
        # Half of it is cut away, and what is left shows on the skin alone.
        self.cut = h = VMobject(fill_opacity=0, stroke_color=line.colour, stroke_width=2 * line.width / STROKE_WIDTH_UNIT, stroke_opacity=line.opacity)
        rest, on = self.piece_of("mouth", name)[3], self._along_lips(name)
        rest, each = on @ rest, 2 if name == OPENS else 5
        verbs = np.array([_V.MoveTo, *[_V.CubicTo] * each] * (len(on) // (3 * each + 1)), np.uint8)
        four = _four(verbs)
        self.face._skin.add(h)
        h._set_points(np.c_[rest[four], np.zeros(len(four))], breaks=tuple(range(4 * each, len(four), 4 * each)))  # once it is there, as the clip's
        h.node.blend, self.face._skin.node.isolate = fb.BlendMode.Atop, True
        if name == ENDS:  # as long as the opening is on its way to the face there is nothing to go along
            h.visible = functools.reduce(X.logical_or, [self._part_of("much", k, 0).node.read("value", 0) >= CAME / 2 for k in self.endings])
        self.pieces["mouth"].append((h, verbs, None, rest, CUT))
        self.bending.append(h)

    def _along_lips(self, name: str) -> np.ndarray:
        """The points of the line, by shares of those of the outline that the skin is seen in. From the side two cubics for each lip, from the edge of the face to the
        mouth: between them there is none, for one looks into the mouth. Before that view comes the cheek past the mouth has its edge. The opening goes on far out
        past the edge of the face, and the line no farther than there may be skin, for the box of a head has it in it."""
        all_ = np.identity(len(self.piece_of("mouth", name)[3]))
        whole = [len(e.rest) for e in self.endings.values()]
        runs = [all_[OPENING]] if name == OPENS else [all_[len(all_) - sum(whole[k:]):][:16] for k in range(len(whole))]
        for run in runs:
            for edge, far in ((3, slice(0, 3)), (12, slice(13, 16))):
                run[far] = run[edge] + PAST * (run[far] - run[edge])
        return np.concatenate([run[np.r_[0:7, 9:16]] if name == OPENS else run for run in runs])

    def _part_of(self, *key) -> Pair:
        """A value of this view's or of one beside it by so much as it goes there (`go`), worked out once for all that reads it: `("left", what, sides, c)` what
        is left of a value of its own that goes to those `sides`; `("to", side, whether the other's, what, c)`; `("much", side, x or y)`; `("flat", side, what,
        c)`, what of it is aside and goes as it gets narrower, None for a place itself, and `("shut", ...)` all of it as fast; and as `Ending` counts it,
        `("all", ...)` and `("ahead", ...)` like `"to"`, and `("steps", side, x or y)`, each also with `THERE`, nothing of it until the opening is at the face."""
        if key not in self.by_side:
            self.by_side[key] = self._value(Pair())
        return self.by_side[key]

    def _raw(self, what, c: int) -> Pair:
        """The value of a way of bending or of a feature, whatever is beside it."""
        return self.ways[what][1][c] if what in self.ways else self.face._pairs[what, c]

    def go(self, near: Sequence, lean=0.0) -> None:
        """`near`: how much of the way it goes to each of the views beside it; `lean`: how far its upright line is tilted."""
        for (kind, *key), v in self.by_side.items():
            there = lambda much, side: much if not kind.endswith(THERE) else X.where(X.lift(near[side]) >= CAME / 2, much, 0.0)  # noqa: B023, E731
            kind_ = kind.removesuffix(THERE)
            if kind_ in ("much", "steps"):
                side, k = key
                much = near[side] if kind == "much" else there(self.endings[side].steps(near[side]), side) - sum(self.endings[side].far)
                value = (0.0, much) if k else (much, 0.0)
            elif kind == "left":
                what, sides, c = key
                opened = what == self.skin and self._opened.start <= c < self._opened.stop
                left, raw = 1.0 - sum((near[k] if not opened or (by := self.opens_by(k)[0]) == 1 else by * near[k] for k in sides), 0.0), self._raw(what, c).node
                value = left * raw.read("value", 0), left * raw.read("value", 1)
            elif kind in ("flat", "shut"):
                side, what, c = key
                x, y = ((1.0 - c, float(c)) if what is None else (self._raw(what, c).node.read("value", k) for k in (0, 1)))
                much = X.minimum(1.0, NARROWS * near[side])
                if kind == "shut":
                    value = much * x, much * y
                else:
                    u, v_ = (1.0, 0.0) if _none(lean) else (X.cos(lean), X.sin(lean))
                    far, up = much * (u * x + v_ * y), X.smoothstep(much, over=(.6, 1.0)) * (u * y - v_ * x)  # and at last as low as narrow, not a hair
                    value = far * u - up * v_, far * v_ + up * u
            else:
                side, others, what, c = key
                b, much = self.beside[side], near[side] if kind == "to" else there(1.0 if kind_ == "all" else self.endings[side].steps(near[side]), side)
                x, y = ((self.next(side) if others else self)._raw(what, c).node.read("value", k) for k in (0, 1))
                (p, q), (r, s) = b.M.tolist() if others else ((1.0, 0.0), (0.0, 1.0))
                value = much * (p * x + q * y), much * (r * x + s * y)
            write(v.node, "value", tuple(map(fold, value)))

    @property
    def _opened(self) -> slice:
        """Which of the values of the skin are those of an open mouth."""
        return slice(OPENED, OPENED + len(self.own.opening))

    def opens_by(self, side: int) -> tuple[float, float]:
        """By how much faster than the rest the way in which a mouth opens this skin goes as it goes toward the view at a side, and that one's comes: a face seen
        from the side opens its edge whole as long as it is there, so another has all of that where the two change, and nothing of its own."""
        if self.face._lips is not None:
            return 0.0, 0.0
        return (1.0, 1.0) if self.next(side).face._lips is None else (2.0, 2.0)

    def bending_by(self, how: tuple) -> tuple:
        """All that bends what is laid on it in the way `how`, and the values that go with it."""
        way, pairs, _ = self.ways[how]
        sides = tuple(k for k, b in enumerate(self.beside) if how in b.toward)
        if not sides:
            return way, pairs
        out = [self._part_of("left", how, sides, c) for c in range(len(pairs))]
        for k in sides:
            out += self._going(k, how)
        return Together((way, *(self.beside[k].toward[how][0] for k in sides))), out

    def _going(self, side: int, how: tuple) -> list[Pair]:
        """The values of the `Toward` by which what is laid on it so goes to a side."""
        by = ((others, what, (self.next(side) if others else self).ways[what][0]) for others, what in self.beside[side].toward[how][1])
        return [self._part_of("much", side, 0), self._part_of("much", side, 1), *(self._part_of("to", side, others, what, c) for others, what, way in by for c in range(len(way)))]

    def feature_by(self, whose: str, k: int) -> tuple[np.ndarray, list[Pair]]:
        """What moves the points of a feature's piece, and by which values. Where a view beside it has the same piece it goes into that one's shape, of a mouth
        that is seen from the side into the half of it. Else it goes with the skin that it lies on, where both have some, and where that view has none of all the
        feature it is gone before the two change."""
        (_, verbs, matrix, rest, name), live = self.pieces[whose][k], self.live[whose]
        if name == CUT:
            of = ENDS if self.features.opens is None else OPENS
            nth = next(i for i, p in enumerate(self.pieces[whose]) if p[4] == of)
            columns, values = self._ended_by(len(self.pieces[whose][nth][3]), THERE) if of == ENDS else self.feature_by(whose, nth)
            return self._along_lips(of) @ columns, values
        if name == ENDS:
            return self._ended_by(len(rest))
        columns, values, met = [], [], []

        def add(side: int, others: bool, what: str, on: Sequence[int], rows_: np.ndarray, points: np.ndarray | None = None) -> None:
            """By so much as it goes there, these of the values of a feature, and of itself `points`."""
            if points is not None:
                columns.append(points)
                values.extend(self._part_of("much", side, i) for i in (0, 1))
            columns.append(rows_)
            values.extend(self._part_of("to", side, others, what, c) for c in on)

        for side, b in enumerate(self.beside):
            its, theirs, there = self.next(side), b.called(whose), lambda points, b=b: points @ b.M.T + b.t
            on = its.live.get(theirs, ())
            same = self._alike(whose, k, side)
            if same is not None and whose != "mouth":
                met.append(side)
                to = in_order(verbs, rest, there(same[3]))
                add(side, True, theirs, on, same[2][to][:, on], there(same[3][to]) - rest)
            elif same is not None:
                met.append(side)
                to, mine = self.along(name).on(its.along(name), b.swapped)
                add(side, True, theirs, on, same[2][to][:, on], there(same[3][to]) - rest + rest[mine] - rest)
                if np.any(mine != np.arange(len(mine))):
                    add(side, False, whose, live, (matrix[mine] - matrix)[:, live])
            elif whose == "mouth" and on and self.features.aside and not its.features.aside:  # it goes with the front of the open lips, of the upper or the lower one
                edge = self.along("mouth inside").at_the(.5)[[int(name == OPENS and i < OPENING.start + LOWER) for i in range(len(rest))]]
                to = self.along("mouth inside").on(its.along("mouth inside"), b.swapped)[0][edge]
                (_, _, own, at, _), (_, _, other, at_, _) = (v.piece_of("mouth", "mouth inside") for v in (self, its))
                add(side, True, theirs, on, other[to][:, on], there(at_[to]) - at[edge])
                add(side, False, whose, live, -own[edge][:, live])
            else:
                all_ = None  # the places that say how all of it goes with the skin, where that is one way
                if whose == "mouth" and theirs not in its.pieces:  # it goes out of sight past the edge of the face, where its front is
                    front = self.along("mouth inside").at_the(.5) if self.features.aside else slice(None)
                    _, inner, middle, at, _ = self.piece_of("mouth", "mouth inside")
                    all_ = inner, at, front
                    # closed, as the head has it turned: the first three values are that, the last where it is, and those between them its shapes
                    turn = np.array([c < 3 or c == matrix.shape[1] - 1 for c in live])
                    flat = np.c_[np.tile(middle[front][:, live].mean(0) * turn, (len(rest), 1)) - matrix[:, live], at[front].mean(0) - rest]
                    if name == OPENS:  # the opening closes at the edge of the face, and what is far out of that stands
                        i = np.arange(len(rest)) - OPENING.start
                        flat *= np.clip(np.minimum(i, OPENING.stop - OPENING.start - 1 - i) / 3, 0, 1)[:, None]
                    columns.append(flat)
                    values += [self._part_of("shut", side, what_, c) for what_, those in ((whose, live), (None, (0, 1))) for c in those]
                elif whose != "mouth" and (its.features.aside or theirs not in its.pieces):  # on the far side of the face: it gets narrower and has no width where that comes
                    of = whose.removesuffix(" look")
                    _, white, middle, at, _ = self.pieces[of][0]  # all of an eye together, to the middle of its white
                    all_ = white, at, slice(None)
                    columns.append(np.c_[np.tile(middle[:, self.live[of]].mean(0), (len(rest), 1)), -matrix[:, live], at.mean(0) - rest])
                    values += [self._part_of("flat", side, name_, c) for name_, those in ((of, self.live[of]), (whose, live), (None, (0, 1))) for c in those]
                if self.skin in b.toward:
                    toward, ((others, what),) = b.toward[self.skin]
                    goes = lambda way: rows(verbs, rest, way) if all_ is None else np.tile(rows(all_[0], all_[1], way)[all_[2]].mean(0), (len(rest), 1))  # noqa: E731
                    w, its_ = goes(toward), goes(self.own.way)
                    if whose == "mouth":  # the skin goes with that as it opens, and not the other way
                        its_[:, self._opened] = 0
                        if all_ is None:
                            w[:, 2:][:, toward.opened[0]] = 0
                    elif all_ is None:
                        its_[:, self._opened] *= self.opens_by(side)[0]
                    add(side, others, what, range(len(toward) - 2), w[:, 2:], w[:, :2])
                    add(side, False, self.skin, range(len(self.own.way)), -its_)
        own = [self._part_of("left", whose, tuple(met), c) if met else self.face._pairs[whose, c] for c in live]
        return np.concatenate([matrix[:, live], *columns], axis=1), [*own, *values]

    def _ended_by(self, n: int, when: str = "") -> tuple[np.ndarray, list[Pair]]:
        """What moves the points of the outline that the skin is seen in, `n` of them, the openings last (`Ending`); `when` `THERE` only from when they are at the
        face on, and before that nothing brings them far out."""
        columns, values, live = [], [], self.live["mouth"]
        at = n - sum(len(e.rest) for e in self.endings.values())
        for side, e in self.endings.items():
            on, of = self.next(side).live.get("mouth", ()), len(e.rest)
            there = np.zeros((n, 3 * len(on) + 2 * len(live) + 4))
            its = e.theirs[:, on], e.to[:, on], np.tile(e.ahead[on], (of, 1)), e.own[:, live], -e.own[:, live], -e.apart, np.tile(e.way, (of, 1))
            there[at:at + of] = np.concatenate(its, 1)
            columns.append(there)
            values += [*(self._part_of(kind, side, True, "mouth", c) for kind in ("all" + when, "to", "ahead" + when) for c in on), *(self.face._pairs["mouth", c] for c in live),
                       *(self._part_of("to", side, False, "mouth", c) for c in live), *(self._part_of(kind, side, i) for kind in ("much", "steps" + when) for i in (0, 1))]
            at += of
        return np.concatenate(columns, 1), values

    def _alike(self, whose: str, k: int, side: int) -> tuple | None:
        """The same piece of a feature in the view beside this."""
        (_, verbs, _, _, name), nth = self.pieces[whose][k], sum(p[4] == self.pieces[whose][k][4] for p in self.pieces[whose][:k])
        b = self.beside[side]
        same = self.next(side).piece_of(b.called(whose), b.called(name), nth)
        return same if same is not None and (whose == "mouth" or np.array_equal(same[1], verbs)) else None

    def piece_of(self, whose: str, name: str, nth: int = 0) -> tuple | None:
        them = [p for p in self.pieces.get(whose, ()) if p[4] == name]
        return them[nth] if nth < len(them) else None

    def along(self, name: str) -> Run:
        return Run.of(len(self.piece_of("mouth", name)[3]), self.features.aside)

    # -- what follows from what the head does --------------------------------------------------
    def lay(self, does: Does, pose: Mapping, later: Callable[[Mapping], Turn]) -> None:
        """Has it do that, as `Face._lay` has a drawing by itself."""
        face, self.turned = self.face, does.turn
        face._tie_linings()
        values = self.features.values(pose, look=does.look, blink=does.blink, turn=does.turn, tall=does.tall, sits=self.own.sits)
        jaw = self._jaw(does.lean, pose, None if face._lips is None else values.get("mouth"), does.tall)
        if face._lips is None:
            face._place_spots(self.own.middle, does, jaw)
        self.live |= face._feature_values(values)
        face._pose_ways(self.ways, does, jaw, later)

    def swing(self, does: Does) -> None:
        """Has the skin of a face seen from the side go with the lips as they are, on the way to another view too: the front of each lies on its edge."""
        if self.face._lips is None:
            return
        k = next(k for k, p in enumerate(self.pieces["mouth"]) if p[4] == "mouth inside")
        by = self.bent_as.get("mouth")
        if self.swings is None or self.swings[0] != by:
            fronts = self.along("mouth inside").at_the(.5)
            (columns, moved), (way, goes) = self.feature_by("mouth", k), self.bending_by(self.skin)
            skin = way.weights(self.pieces["mouth"][k][3][fronts])
            skin[:, self._opened] = 0
            self.swings = by, columns[fronts], moved, skin, goes
        _, lips, moved, skin, goes = self.swings
        read = lambda pairs: [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs]  # noqa: E731
        moved, goes = read(moved), read(goes)
        up, low = (tuple(fold(_sum(a, moved, i) - _sum(b, goes, i)) for i in (0, 1)) for a, b in zip(lips, skin))
        moves = self.own.opening.moves(Swung(0.0, 0.0, low, up))
        for t, m in zip(self.ways[self.skin][1][OPENED:], moves):
            write(t.node, "value", tuple(map(fold, m)))
        self.face._place_spots(self.own.middle, does, self._chin(moves))

    def _chin(self, moves: Sequence[tuple]) -> tuple:
        """How far the chin goes in a face seen from the side by these values of its opening."""
        there = self.own.opening.weights(self.face._chin)[0]
        return tuple(fold(_sum(there, moves, i)) for i in (0, 1))

    def _jaw(self, roll, pose: Mapping, mouth: Sequence | None = None, tall: float = 1.0) -> Swung:
        """The way the chin goes in a pose, down along the face as that is tilted, and the middle of each lip by the values `mouth` of that, where they are
        given. Of a face seen from the side the lips' middle is their front, and the chin goes with the lower one."""
        up = low = 0.0, 0.0
        if mouth is not None:
            matrix = self.piece_of("mouth", "mouth inside")[2]
            up, low = (tuple(fold(sum((float(matrix[k, c]) * mouth[c][i] for c in range(3, len(mouth) - 1) if matrix[k, c]), 0.0)) for i in (0, 1))
                       for k in self.along("mouth inside").at_the(.5))
        if self.face._lips is not None:
            return Swung(*self._chin(self.own.opening.moves(Swung(0.0, 0.0, low, up))), low, up)
        down = self.features.jaw(pose)
        if tall != 1 and not _none(down):
            down = down * tall
        if _none(down) or _none(roll):
            return Swung(0.0, fold(-1.0 * X.lift(down)), low, up)
        return Swung(fold(X.sin(roll) * down), fold(-1.0 * X.cos(roll) * down), low, up)

    def bend_features(self) -> None:
        """Has each feature go by the values it has now, and by those of the views beside it."""
        for whose in self.live:
            by = self.live[whose], *(self.next(k).live.get(b.called(whose)) for k, b in enumerate(self.beside))
            if by == self.bent_as.get(whose):
                continue
            self.bent_as[whose] = by
            for k, (h, verbs, _, rest, name) in enumerate(self.pieces[whose]):
                columns, pairs = self.feature_by(whose, k)
                shape = Bendable(verbs, rest, np.ones(int(np.sum(verbs == _V.CubicTo)), np.uint32), np.zeros((len(rest), 0)))
                values = [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs]
                bend(h, Bent(self.face, (whose, k), np.eye(2), np.zeros(2)), shape, columns, values, put=setattr if h._bent is None else write)
                outline = self.kept.one((whose, name, k), h.node.terms[0][0])
                for n in both(h.node):
                    n.terms = ((outline, n.terms[0][1]), *n.terms[1:])

    # -- for light, and for who reads it ---------------------------------------------------------
    def comes_to(self, part: str) -> tuple:
        """As `Face._comes_to`, and so too where the head changes to a view beside this one."""
        how, opens, out = self.skin, self._opens(part), []
        none = [np.zeros((len(b.toward[how][0]), 2)) if how in b.toward else np.zeros((0, 2)) for b in self.beside]
        for turned in ((0.0, 0.0, 0.0), *POSES):
            for jaw, places in opens.items():
                moved, points = self._there(turned, jaw, places)
                out.append((np.concatenate([moved, *none]), _ring(points)))
        for k, b in enumerate(self.beside):
            its, theirs, (turn, turned) = self.next(k), b.called(part), b.turns
            toward, ((others, what),) = b.toward.get(how, (None, ((False, None),)))
            has = its._opens(theirs) if theirs in its.pieces else {}
            for n, (jaw, places) in enumerate(opens.items()):
                wide, them = list(has.items())[min(n, len(has) - 1)] if has else (Swung(0.0, 0.0), None)  # it opens as far in the one as in the other
                if has:  # the front of the lips is halfway between the two
                    jaw, wide = self._met_at(jaw, b.M, wide), its._met_at(wide, np.linalg.inv(b.M), jaw)
                moved, points = self._there(turn, jaw, places)
                half = np.concatenate([moved, *none])
                if toward is not None:
                    theirs_ = its._there(turned, wide, them if has else places[:1], what)[0] @ b.M.T if others else moved
                    left = moved / 2
                    left[self._opened] = moved[self._opened] * (1 - self.opens_by(k)[0] / 2)
                    half = np.concatenate([left, *none[:k], np.eye(2) / 2, theirs_ / 2, *none[k + 1:]])
                if has:
                    q = _ring(its._there(turned, wide, them)[1]) @ b.M.T + b.t
                    points = ((_ring(points)[:, None] + q) / 2).reshape(-1, 2)
                elif toward is not None:
                    at = self._there((0.0, 0.0, 0.0), Swung(0.0, 0.0), places)[1]
                    points = points + self.bending_by(how)[0].weights(at) @ half - self.own.way.weights(at) @ moved
                out.append((half, _ring(points)))
        return tuple(out)

    def _met_at(self, jaw: Swung, M: np.ndarray, other: Swung) -> Swung:
        """A jaw where the view changes places with one that has the `other`, whose places `M` takes to its own."""
        return jaw if self.face._lips is None else jaw._replace(**{k: tuple(((np.array(getattr(jaw, k)) + M @ getattr(other, k)) / 2).tolist()) for k in ("low", "up")})

    def _opens(self, part: str) -> dict[tuple, np.ndarray]:
        """The places of a feature's outlines in all its shapes, in the head's own space, by how far the chin goes for them."""
        out = {}
        for says, places in self.features.comes_to(part, MOST):
            mouth = self.features.values(says, sits=self.own.sits, m=np).get("mouth") if "mouth" in self.pieces else None
            x, y, *lips = self._jaw(0.0, says, mouth) if self.features.jaw(says) else Swung(0.0, 0.0)  # what little closed lips do is not told apart
            jaw = Swung(float(fold(x)), float(fold(y)), *(tuple(float(fold(v)) for v in lip) for lip in lips))
            out.setdefault(jaw, []).append(np.c_[self.own.held(part, places), np.zeros(len(places))] + self.own.sits.get(part, 0.0))
        return {jaw: np.unique(np.concatenate(them), axis=0) for jaw, them in out.items()}

    def _there(self, at: Sequence[float], jaw: tuple, places: np.ndarray, how: tuple | None = None) -> tuple[np.ndarray, np.ndarray]:
        """What bends it by the way `how`, or what lies on its skin, in a pose, and where places of the head's own space are then."""
        how = self.skin if how is None else how
        pose, turn = self.face._pose(how, at, jaw)
        return self.ways[how][0].moved(*pose), np.array(self.form.at(places, turn), float)

    def sheet(self, how: tuple) -> Sheet:
        way, pairs = self.bending_by(how)
        own = self.ways[how][0]
        poses = [own.moved(*p) for p in self.poses[how]]
        if them := [b.toward[how][0] for b in self.beside if how in b.toward]:
            none = [np.zeros((len(toward), 2)) for toward in them]
            half = [np.concatenate([toward.halfway[0], *none[:k], toward.halfway[1], *none[k + 1:]]) for k, toward in enumerate(them)]
            poses = [*(np.concatenate([p, *none]) for p in poses), *half]
        edge = Together((own, *(t.flat or t for t in them))) if any(t.flat is not None for t in them) else None
        return Sheet(way, [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs], poses, self.face._over(own), edge)

    def lamp(self, how) -> Callable | None:
        """`Posed._lamp`. A head of one drawing turns no farther than its paint does, and is lit as it was drawn."""
        (what, way), turn = how, self.turned
        return None if not self.beside or what == "body" or what == "art" and way[2] == "body" or all(map(_none, turn[:2])) else self._lamp

    def _lamp(self, place: Sequence, far: bool) -> tuple[tuple, float]:
        # Its tilt is seen in the drawing itself, which goes round in the plane with it: only its turn and its nod are not.
        turn, middle = self.turned, (0.0, 0.0)
        c, s = (1.0, 0.0) if _none(turn.roll) else (X.cos(turn.roll), X.sin(turn.roll))
        if not far:
            middle = self.form.frame(turn, X)[1]
            x, y, z = place[0] - middle[0], place[1] - middle[1], place[2]
            place = FARTHER * x, FARTHER * y, FARTHER * (z - X.minimum(DEEP * float(self.form.radii[2]), .5 * z))
        if not all(map(_none, self.seen_from)):
            place = from_there(place, *self.seen_from)
        own = self.form.light((c * place[0] + s * place[1], c * place[1] - s * place[0], place[2]), Turn(turn.yaw, turn.pitch), X)
        return tuple(map(fold, (c * own[0] - s * own[1] + middle[0], s * own[0] + c * own[1] + middle[1], own[2]))), 1.0 if far else FARTHER

    def posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """`Face._posed`: where places of a drawing of it are, or for a piece of a feature its points."""
        whose, k = how
        if whose == "art":
            way, pairs = self.bending_by(k)
            by = way.weights(points)
        else:
            columns, pairs = self.feature_by(whose, k)
            by = columns[_four(self.pieces[whose][k][1])]
        return points + by @ now([v for t in pairs for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)

    def moved(self, path) -> np.ndarray:
        """`Posed._moved`: a path that is drawn by itself goes to its like in the view beside, and an ear behind the cheek, which where they lie does not say. So it
        is read by what bends the path itself."""
        node = path.node
        outline = np.asarray(node.terms[0][0], float)
        goes = sum((np.asarray(m, float) @ now(values, f"where {path!r} is").reshape(-1, 2) for m, values in node.terms[1:]), np.zeros_like(outline))
        return as_drawn(path._pts[:, :2], path._bent.shape, outline, goes)


def from_there(place: Sequence, round_, over) -> tuple:
    """Where a place or a direction, x, y and towards the viewer, is for a camera that has gone so far round and over it."""
    x, y, z = place
    x, z = X.cos(round_) * x - X.sin(round_) * z, X.sin(round_) * x + X.cos(round_) * z
    return x, X.cos(over) * y - X.sin(over) * z, X.sin(over) * y + X.cos(over) * z


def as_drawn(points: np.ndarray, shape: Bendable, outline: np.ndarray, goes: np.ndarray) -> np.ndarray:
    """How far the `points` of curves go, four each, that were cut as `shape` into an `outline` whose points go `goes`: the ends as that has them, and the handles so
    that the curve is as near to all of its pieces as one can be."""
    pieces, four = np.asarray(shape.pieces, int), _four(shape.verbs).reshape(-1, 4)
    last = np.cumsum(pieces) - 1
    first, of = last - pieces + 1, np.repeat(np.arange(len(pieces)), pieces)
    s = np.linspace(0, 1, 8)[1:-1]
    basis = lambda t: np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3], -1)  # noqa: E731
    a, b = shape.cuts.T
    on, wide = basis(a[:, None] + s * (b - a)[:, None]), (b - a)[:, None, None]  # places on each piece, along the curve it is of
    ends = np.stack([goes[four[first, 0]], goes[four[last, 3]]], 1)
    left = basis(s) @ goes[four] - on[:, :, [0, 3]] @ ends[of]
    normal, right = np.zeros((len(pieces), 2, 2)), np.zeros((len(pieces), 2, 2))
    inner = on[:, :, 1:3]
    np.add.at(normal, of, wide * inner.transpose(0, 2, 1) @ inner)
    np.add.at(right, of, wide * inner.transpose(0, 2, 1) @ left)
    out = np.concatenate([ends[:, :1], np.linalg.solve(normal, right), ends[:, 1:]], axis=1)
    quads = np.asarray(points, float).reshape(-1, 4, 2)
    if len(quads) == len(pieces):
        return out.reshape(-1, 2)
    # One that only closes the outline may be in the one and not in the other.
    at = np.concatenate([outline[four[first, 0]], outline[four[last, 3]]], axis=1)
    return out[[int(np.abs(at - (*q[0], *q[3])).sum(1).argmin()) for q in quads]].reshape(-1, 2)


def _sum(row: np.ndarray, values: Sequence[tuple], i: int):
    """What the values, an x and a y each, come to by this row of how much there is of each."""
    return sum((float(w) * v[i] for w, v in zip(row, values) if w), 0.0)


def _four(verbs) -> np.ndarray:
    """Which points of an outline of cubics are the four of each."""
    out, at = [], 0
    for v in verbs:
        if v == _V.CubicTo:
            out += range(at - 1, at + 3)
            at += 3
        elif v == _V.MoveTo:
            at += 1
    return np.array(out, int)


__all__ = ["Beside", "Kept", "Own", "View", "from_there"]
