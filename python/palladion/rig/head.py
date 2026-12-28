"""`P.Face`: a head that turns, and a face that acts and looks at things.

**What is drawn of the head lies on a rounded form** (`form.Form`) and is bent by the head's turn as a drawing on a ball would be,
its curves cut once for it (`bend`). **The features** are `face.Features`: eyes, brows and a mouth, each one drawing that goes into any of
its shapes. Every outline is a constant matrix times a few values, and the values are expressions of the face's controls: how far it has
turned, where it looks, how much there is of each shape.

**The eyes go to a thing at once and the head comes after** (`gaze`). What is looked at is a point, and where the irises stand is what the
head's own turn leaves of the way there. So eyes that stay on something turn back in a head that goes on turning, with nothing said of it.

**What a face does is decided once and laid out by each drawing.** `Acting` is what is told: from all that is said and looked at it
finds how the head is turned, where the eyes stand and the lids (`_decide`). A `Face` has its drawing laid out so (`view.View.lay`), and
`turnaround.Head`, which has several of them, has each.

**A `Face` is one drawing by itself, whatever it is in.** How that is bent, by where its edge is and what is beside it as one view of a head, is kept in its
`_as` (`view.View`): made of the drawing when that is there, by itself or in a head, and thrown away when more is laid on it or a copy comes out of the head."""

from __future__ import annotations

import functools
import math
import zlib
from dataclasses import dataclass, replace
from typing import Callable, Iterator, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.copying import LATER, SHADOW
from palladion.mobject.handle import Mobject
from palladion.mobject.layer import Layer, line_scale
from palladion.mobject.membership import owner_of
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.mobject.vmobject import VMobject
from palladion.timeline.stepped import Stepped

from . import feels
from .bend import TOLERANCE, Bendable, bendables, cubics
from .drawings import largest as heaviest
from .drawn import Drawings, One
from .expressions import EXPRESSIONS
from .face import BROWS, EYES, Drawn, Features, Ink, Line, Piece
from .far import limits
from .felt import OPENS, SHAKES, Feels, nearest, on_mouth, shown
from .forces import ANSWERS, is_answer
from .form import Alike, Form, Turn, leaning
from .gaze import ABOUT, FOLLOWS, GAZE, LIDS, STEADY, is_share
from .lining import lining
from .neck import ALONG, BENDS, LATE, Stand, UnderJaw
from .parts import Bent, bend, bent_by, map_of, outline_of, outlines
from .places import Follow
from .points import Place
from .pose import FELT, Controls, Pose, follows
from .posed import Posed
from .reads import Pair, by_itself, held, hold, now, place_of, write
from .sees import Sees
from .sheet import Laid, Sheet
from .skeleton import SIDES, Placed
from .skin import Added, Later, Pull
from .spring import Spring, following
from .tone import alike, largest, painted_at, paints, shades, tone

_V = fb.PathVerb
#: What a face is called in its own poses, and the numbers these have besides the shapes of its features: how far the head has turned from facing us,
#: to positive x, up and counterclockwise; how far the lids are down; where the eyes look, from -1 to 1 of what they can.
ALONE, NUMBERS = "face", {"turn": 0.0, "nod": 0.0, "tilt": 0.0, "blink": 0.0, "look x": 0.0, "look y": 0.0}
#: How far behind a head of several views, in radians, what hangs on it comes at the most: its roots hold it, however fast the head spins.
LAGS = .45
#: How far an eye turns, aside and up, when `look` is 1.
ASIDE, UP = .62, .48
#: A head drawn from farther aside than this, in radians, has its features told as they are drawn: the middle of the face is nearly its edge.
ASLANT = .95
#: How far a nose stands out, in halves of the head's width.
NOSE = .15
#: How thick its jaw is over a neck of the same drawing, in the same, and how high that stands out of the light's form, in its own thickness:
#: less than all of it, so that light from the front leaves the chin itself alone.
JAW, JAW_UP = .3, .8
#: And how high its chin lies over its neck, for the shadow that it throws there, in the same.
CHIN = .45
#: How deep what is drawn behind a head lies on its far side, beside what lies before it.
FAR = -.6
#: How much there is of a shape of a feature at the most, as an act may go past it.
MOST = 1.15
#: Poses at the ends of what a drawing is good for, for which its curves are cut: its turn, its nod and its tilt.
POSES = (.42, 0, 0), (-.42, 0, 0), (0, .32, .2), (0, -.32, -.2), (.3, .2, 0), (-.3, -.2, 0)
#: How far before the picture what is looked at is thought to be, in widths of the head: a thing one head beside the eyes is then some 20 degrees off.
BEFORE = 2.6


class Spot(Place):
    """A place on a face, `face["left eye"]`: to follow, to attach to. It draws nothing and goes with the head."""

    def _refused(self, *_args, **_kwargs):
        raise TypeError(f"{self!r} goes with the head: turn it (`face.animate.set(turn=.3)`), change the feature (`set(mouth=\"oh\")`), or have the "
                        "face look at something (`look_at`)")

    shift = move_to = next_to = to_edge = to_corner = scale = stretch = align_to = rotate = set_angle = reach = release = _refused


class Does(NamedTuple):
    """What a face does: how its head is turned, where its eyes look, from -1 to 1, and how far its lids are down over all else they do. `lean`: how
    far its upright line is tilted; `tall`: how much higher than drawn its mouth opens; `stands`: how far the upper end of its neck is turned in the
    picture and the body about its own line (`neck.Stand`)."""

    turn: Turn
    look: tuple
    blink: object
    lean: object = 0.0
    tall: float = 1.0
    stands: tuple = (0.0, 0.0)


class Acting(Feels, Sees):
    """A face that is told what to do, of one drawing (`Face`) or of several (`turnaround.Head`)."""

    #: A point of the figure it is on.
    _among = None

    #: The turns and the nods that a gaze by itself takes the head to, how far before the picture what it looks at is, and how much farther round than the
    #: head goes what hangs from it.
    _round_by, _far, _farther = ((-.55, .55), (-.4, .4)), 1.0, 1.25

    #: How far behind it that comes at the most, None as far as its spring lets it.
    _lags = None

    #: How it stands on its neck, how far each frame the body comes after its turn, and a body drawn by itself: its way of bending and the values, of the one from
    #: the front (None) and of the one from behind ("back"), and the paths of both.
    _stand, _turning, _body = None, None, None

    #: The neck among what it stands on, as somebody last asked (`_find_neck`), and what it then was found by.
    _neck = None

    #: The time, for what of a feeling goes to and fro by itself (`felt.SHAKES`).
    _clock = None

    def _acts(self, features: Features, expressions: Mapping, centre, radii, eyes, alive: float, **rest) -> None:
        """Before the layer is made. `centre`, `radii`: its head's form; `eyes`: the place between its eyes, from which it looks; `rest`: numbers
        of its poses that are other than 0 as it was drawn."""
        self.expressions, self.alive = {**EXPRESSIONS, **expressions}, float(alive)
        self._begin(Controls(None, features.drawings, pairs=features.pairs, whole={ALONE: self.expressions}, alone=ALONE, numbers={ALONE: NUMBERS | rest}, sees=ALONE))
        self._centre, self._radii, self._looks_out = (tuple(map(float, v)) for v in (centre, radii, eyes))
        self._carried_by: tuple | None = None  # what the collar is on, in a figure: that joint, and the one that carries the head
        self._blinks = None if not alive else self._blinking(self.alive)

    @property
    def _seed(self) -> int:
        """Which of all faces it is, for what each does in a way of its own."""
        return zlib.crc32(np.round([*self._centre, *self._radii, *self._eyes_drawn()], 6).tobytes()) % 997

    # -- what is said of it ----------------------------------------------------------------
    def set(self, expression: str | Mapping | None = None, **said):
        """Changes what the face does and leaves the rest: `set("happy")`, `set({"happy": .5, "surprised": .3})`, `set(turn=.3, nod=-.1)`
        (radians, 0 at us), `set(look=(.5, .1))`, `set(blink=1)`, `set(mouth="oh", eyes={"wide": .5})`. Before the first play a number may be a value to follow."""
        c, says = self._controls, {} if expression is None else {expression: 1.0} if isinstance(expression, str) else dict(expression)
        own = {n.replace(" ", "_"): n for n in ("turn", "nod", "tilt", "blink", "look", *c.pairs, *c.drawings, *self.expressions)}
        said = {n.replace(" ", "_"): v for n, v in said.items()}
        self._may_set(said, own)
        says |= {own[n]: said.pop(n) for n in list(said) if n in own}
        if says:
            self._tell(c.told({ALONE: says}, follows))
        return super().set(**said) if said else self

    def look_at(self, target, head: float = FOLLOWS):
        """Looks at a point or an object, and goes on looking at it wherever it goes: `face.animate.look_at(bird)`. The eyes are there in two or three
        frames, the head sets out after them and goes by `head` of the way (0: the eyes alone) while they turn back in it, and on a large turn the lids
        fall; a play of half a second or more has time for it. None: it looks where its pose says. In an act it is `{"gaze": {"at": bird, "head": .45}}`."""
        return self.set_pose({GAZE: None if target is None else {"at": target, "head": head}})

    def _followed(self, via) -> str:
        return "`face.look_at(dot)`, which goes on looking at the dot wherever it goes, `face.set(turn=v)`, `face.set(mouth={\"oh\": v})`"

    def _looks(self) -> "Acting":
        return self._itself

    def _value(self, control) -> ValueTracker:
        new = control[0] == FELT and control not in self._itself._said
        got = super()._value(control)
        if new and (among := self._itself.__dict__.get("_among")) is not None and (figure := among.rig) is not None:
            figure._unsettled = True  # its chest and its shoulders do something of it too
        return got

    def _felt(self) -> dict:
        """What it does besides for what it feels (`felt.shown`)."""
        read = lambda t: t.node.read("value", 0)  # noqa: E731
        its = {c: read(t) for c, t in self._said.items() if c[0] == FELT}
        if not its:
            return {}
        if self._clock is None and any(c[1] in SHAKES for c in its):
            self._clock = self._own(by_itself(X.time(), 0.0))
        return shown(its, None if self._clock is None else read(self._clock), self._seed)

    def _shapes(self) -> dict:
        """How much there is of each shape of its features, `{(part, ("drawing", name)): value}`."""
        pose, more = {c: v.node.read("value", 0) for c, v in self._said.items() if c[1][0] == "drawing"}, self._felt()
        return on_mouth(pose, more) if more else pose

    def _may_have(self, control) -> None:
        if control[0] == FELT:
            return
        if control[0] != GAZE:
            super()._may_have(control)
        elif is_share(control) and isinstance(control[1][1], str):
            self._named_place(control[1][1])

    def _named_place(self, name: str) -> Place:
        """A place of the figure it is on."""
        if self._among is None or self._among.rig is None:
            raise ValueError(f"{self!r} looks at a point or an object, and not at {name!r}: it is on no figure, whose places have names")
        places = self._among.rig._places
        return places[name] if name in places else self._among.rig._unknown(name)

    # -- what follows from that ------------------------------------------------------------
    def _way_to(self, thing, turned) -> tuple:
        """How far aside and up a thing lies that it looks at, from straight before the picture; `turned`: how far round the head is."""
        if isinstance(thing, str):
            thing = Follow(*self._named_place(thing).live.get_center()[:2])
        (x, y), (tx, ty) = self._looks_out, self._inwards(thing.point, captured=False, live=True)
        return X.arctan2(tx - x, self._far), X.arctan2(ty - y, self._far)

    def _toward(self, turn, nod, shares: Mapping) -> tuple[tuple, tuple]:
        """The turn and the nod of a head that its poses have at `turn` and `nod` and that looks at things, and how far aside and up its eyes go in it.
        `shares`: how much each is looked at, by the controls that say so."""
        goes, eyes = [0.0, 0.0], [0.0, 0.0]
        ways = {thing: self._way_to(thing, turn) for thing in dict.fromkeys(c[1][1] for c in shares)}
        for (_, (what, thing)), much in shares.items():
            if what == "head":
                goes = [v + much * (w - base) for v, w, base in zip(goes, ways[thing], (turn, nod))]
        if any(what == "head" for _, (what, _) in shares):
            turn, nod = (_faces(v, more, *most) for v, more, most in zip((turn, nod), goes, self._gaze_goes()))
        for (_, (what, thing)), much in shares.items():
            if what == "eyes":
                eyes = [v + much * (w - base) for v, w, base in zip(eyes, ways[thing], (turn, nod))]
        return (turn, nod), tuple(eyes)

    def _numbers_said(self) -> dict:
        """The numbers of its poses, as what each reads."""
        read = lambda c: self._said[c].node.read("value", 0) if c in self._said else self._controls.numbers[ALONE][c[1][1]]  # noqa: E731
        return {n: read((ALONE, ("number", n))) for n in NUMBERS}

    def _goes(self, was: Mapping, comes: Mapping, said: Mapping = {}, later: float = 0.0) -> tuple[float, float]:
        """By what angles the eyes and the head go from one look to another, each given by its shares, `later` seconds after this line; `said`: numbers
        of its poses as they are then. `gaze.ABOUT` where a script can't know it."""
        if any(isinstance(c[1][1], str) for c in (*was, *comes)):  # a hand is where the figure has it by all that is said of that
            self._settle()
        said, ends = self._numbers_said() | dict(said), []
        for shares in (was, comes):
            head, eyes = self._toward(said["turn"], said["nod"], {c: v for c, v in shares.items() if isinstance(v, X.Expr) or v})
            ends.append([*head, *(a + b for a, b in zip(head, eyes))])
        try:
            a, b = now(ends, "where it looks", later)
        except (DiagnosticError, NotImplementedError):
            return ABOUT
        head, eyes = (math.hypot(*(b - a)[k:k + 2]) for k in (0, 2))
        return (eyes, head) if math.isfinite(eyes + head) else ABOUT

    def _eyes_drawn(self) -> Sequence[float]:
        """The place between its eyes as it was drawn."""
        raise NotImplementedError

    def _goes_to(self) -> tuple[tuple[float, float], tuple[float, float]]:
        """The least and the greatest turn and nod that its drawings are good for (`far`)."""
        raise NotImplementedError

    def _gaze_goes(self) -> tuple:
        """And those to which a gaze takes it."""
        return tuple((max(a, c), min(b, d)) for (a, b), (c, d) in zip(self._round_by, self._goes_to()))

    def _no_farther(self, name: str, said, which: int):
        """A turn or a nod that follows a value, as far as its drawings go: how far that comes no line of a script says. Numbers are held where they are said (`Sees._fits`)."""
        t = self._said.get((ALONE, ("number", name)))
        if t is None or not isinstance(fold(t.node.base("value")[0]), X.Expr) or math.isinf((ends := self._goes_to()[which])[0]):
            return said
        return X.clip(said, *ends)

    def _decide(self) -> Does:
        """What it does, by all that is said of it and what it looks at."""
        says, read = self._numbers_said(), lambda t: t.node.read("value", 0)
        turn, nod = (self._no_farther(n, says[n], k) for k, n in enumerate(("turn", "nod")))
        look = says["look x"], says["look y"]
        if shares := {c: read(t) for c, t in self._said.items() if is_share(c)}:
            (turn, nod), eyes = self._toward(turn, nod, shares)
            look = tuple(v + X.tanh(X.lift(w) / far) for v, w, far in zip(look, eyes, (ASIDE, UP)))
        lids = [says["blink"], *(read(t) for t in (self._said.get(LIDS), self._blinks) if t is not None)]
        if not (more := self._felt()):
            return Does(Turn(turn, nod, says["tilt"]), look, functools.reduce(X.maximum, lids))
        its = lambda part, k: more.get((part, k), 0.0)  # noqa: E731
        if self._blinks is not None and (t := self._said.get(feels.STARES)) is not None:  # it takes something in, and no lid falls by itself
            lids[-1] = lids[-1] * (1.0 - read(t))
        (low, high), (down, up) = self._goes_to()
        turn, nod = (v if math.isinf(a) else X.clip(X.lift(v), a, b) for v, a, b in ((turn + its("head", "turn"), low, high), (nod + its("head", "nod"), down, up)))
        return Does(Turn(turn, nod, says["tilt"] + its("head", "tilt")), (look[0] + its("face", "look x"), look[1] + its("face", "look y")),
                    1.0 - (1.0 - functools.reduce(X.maximum, lids)) * (1.0 - its("face", "blink")), tall=1.0 + OPENS * its("face", "jawOpen"))

    def _late(self, loose: Spring) -> dict:
        """The values by which something that hangs comes after."""
        new = lambda v=0.0: self._own(ValueTracker(v))  # noqa: E731
        return {"spring": loose, "aside": new(), "up": new(), "tilt": new(), "at": (new(), new()), "along": (new(1.0), new()), "above": (new(), new(1.0))}

    def _later(self, turn: Turn, late: Mapping) -> Turn:
        """The head's turn as what hangs on it has it: on its spring, a little farther round than the head, and left behind by the way the head
        goes and turns in the scene."""
        how, node = late["spring"], self.node
        read = lambda t: t.node.read("value", 0)  # noqa: E731
        a, b, c, d, x, y = (node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
        size = X.sqrt(X.maximum(abs(a * d - b * c), 1e-12))
        ox, oy = self._centre
        far = 4.0 * max(self._radii)
        off = []
        for t, to in zip(late["at"], (a * ox + c * oy + x, b * ox + d * oy + y)):
            write(t.node, "value", (to, 0.0))
            t.node._stepped = Stepped(lambda dt, n=t.node, to=to: following(n, to, frequency=how.frequency, damping_ratio=how.damping_ratio, dt=dt, far=far * size))
            off.append(read(t) - to)
        det = a * d - b * c
        det = X.where(abs(det) > 1e-12, det, 1.0)
        dx, dy = (d * off[0] - c * off[1]) / det, (a * off[1] - b * off[0]) / det
        limit = (.35 if how.limit is None else how.limit) * self._radii[0]
        gone = X.sqrt(dx * dx + dy * dy + 1e-18) / limit
        k = X.tanh(gone) / gone
        after = how.but(limit=None).after
        rolls = []  # which way its x goes in the scene and which its y, each on a spring: turned about, neither jumps
        for name, u, v in (("along", a, b), ("above", c, d)):
            long, was = X.sqrt(u * u + v * v + 1e-18), []
            u, v = u / long, v / long
            for t, to in zip(late[name], (u, v)):
                write(t.node, "value", (to, 0.0))
                was.append(after(t.node, to))
            rolls.append(X.arctan2(u * was[1] - v * was[0], u * was[0] + v * was[1]))
        # Mirrored, one of the two goes the other way at once and the other tells how the head is turned.
        roll = X.where(det < 0, -1.0, 1.0) * X.where(abs(rolls[0]) < abs(rolls[1]), *rolls)
        out = []
        for name, v, more in (("aside", turn.yaw, self._farther), ("up", turn.pitch, self._farther), ("tilt", turn.roll, 1.0)):
            v = fold(v)
            if isinstance(v, X.Expr):
                write(late[name].node, "value", (more * v, 0.0))
                there = after(late[name].node, more * v)
                v = there if self._lags is None else more * v + self._lags * X.tanh((there - more * v) / self._lags)
            out.append(v)
        return Turn(out[0], out[1], out[2] + roll, turn.x + dx * k, turn.y + dy * k)

    def _blinking(self, much: float) -> ValueTracker:
        """The lids by themselves: down for a sixth of a second every few seconds, never evenly, another way for every face, by what was drawn of it alone: a head
        that bends in another way in the next version blinks where it did."""
        rng = np.random.default_rng(zlib.crc32(np.round([*self._centre, *self._radii, *self._eyes_drawn()], 6).tobytes()))
        long, rate = 61.0, 60
        t, down = np.arange(int(long * rate) + 1) / rate, np.zeros(int(long * rate) + 1)
        at = rng.uniform(.8, 2.5)
        while at < long - 1:
            u = t - at
            down = np.maximum(down, _smooth((u + .08) / .08) * (1 - _smooth((u - .04) / .16)))
            at += .28 if rng.random() < .12 else rng.gamma(4.0, .95) / max(much, .05) + .6
        return by_itself(X.sampled(X.SampledTable(0.0, long, down[:, None]), X.mod(X.time(), long), 0), 0.0)

    def _has(self, control) -> bool:
        """The first shape of a feature has what the others leave, and whether its lids are steady is of one look. It has no joints, of which its `rest` says
        one."""
        name, what = control
        if name == ANSWERS:
            return True
        return name == FELT or control != STEADY if name in (GAZE, FELT) else what[0] == "number" or name in self._controls.drawings and what[1] != self._controls.drawings[name][0]

    def _whole_pose(self, says: dict) -> dict:
        for n, shapes in self._controls.drawings.items():
            if all((n, ("drawing", d)) in says for d in shapes[1:]):
                says[n, ("drawing", shapes[0])] = 1.0 - sum(says[n, ("drawing", d)] for d in shapes[1:])
        return says

    # -- on its neck -----------------------------------------------------------------------
    @property
    def _collar(self) -> np.ndarray | None:
        return None if self._stand is None else self._stand.collar

    def _standing(self, turn: Turn, yaw, pitch, own=None, goes=0.0) -> tuple[Turn, tuple]:
        """The head's turn with the way its neck carries it, and how the neck and the body are turned (`Does.stands`). `yaw`, `pitch`: how it is
        turned in all; `own`: how far it is by itself, where it is seen from elsewhere, and `goes`: how much farther round the body is for that."""
        stand = self._stand
        if stand is None:
            return turn, (0.0, 0.0)
        round_ = self._body_turned(yaw if own is None else own) if stand.wide and stand.follows else 0.0
        if self._carried_by is None and stand.wide and stand.follows:
            round_ = fold(round_ - stand.drawn)
        if stand.wide and self._carried_by is None:
            round_ = fold(round_ + goes)
        x, y, upper = stand.carried(yaw, pitch, turn.roll, round_, None if self._carried_by is None else self._collar_now(X))
        return turn._replace(x=x, y=y), (upper, round_)

    def _body_turned(self, yaw):
        """How far round the body is, some time after the head; 0 on a figure, whose it is."""
        round_ = 0.0 if self._carried_by is not None else fold(self._stand.turned(yaw))
        if isinstance(round_, X.Expr):
            self._turning = self._turning or self._own(ValueTracker(0.0))
            write(self._turning.node, "value", (round_, 0.0))
            round_ = LATE.after(self._turning.node, round_)
        return round_

    def _put_body(self, body: Mobject, under: Sequence[tuple], side: str | None = None) -> None:
        """Lays the body on each of the layers `under`, given with the map from its coordinates to those of the head: one drawing, bent as one. `side`: "back" for
        the one from behind, after the one from the front."""
        self._assert_valid_submobjects([body])
        if odd := next((h for h in body.get_family() if isinstance(h, Posed)), None):
            raise ValueError(f"body: {odd!r} moves by itself, so the head is put on it, `rig.add(head, on=\"head\")`, and has no other body")
        _taken_out(body)
        for h in outlines(body):  # once, and the copies have it from that
            outline_of(h)
        copies = [body, *(body.copy() for _ in under[1:])]
        pairs = shapes = None
        ways, values, laid = self._body or ({}, {}, [])
        for b, (layer, M, t) in zip(copies, under):
            layer.add(b)
            paths = [(h, *outline_of(h), *map_of(h, owner_of(layer))) for h in outlines(b)]
            paths = [(h, verbs, pts, M @ A, M @ a + t) for h, verbs, pts, A, a in paths]
            if pairs is None:
                drawn = [(verbs, pts @ A.T + a) for _, verbs, pts, A, a in paths]
                if side is None:  # one from behind is as wide as that from the front
                    self._stand.on(np.concatenate([p for _, p in drawn]))
                way = ways[side] = self._stand.body(side is not None)
                pairs = values[side] = [self._own(Pair()) for _ in range(len(way))]
                shapes = bendables(drawn, way, moves=[way.moved(*p) for p in self._body_poses()], tolerance=min(TOLERANCE, max(self._radii) / 10800))
                columns = [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs]
            for (h, _, _, A, a), shape in zip(paths, shapes):
                bend(h, Bent(self, ("body", side), A, a), shape, shape.weights, columns)
            laid = [*laid, *(h for h, *_ in paths)]
        self._body = ways, values, laid
        self._unsettled = True

    def _body_poses(self) -> list[tuple]:
        return [self._stand.poses(*p)[1:] for p in POSES]

    def _turn_body(self, turn: Turn, stands: tuple, back=0.0) -> None:
        """`back`: how far the one from behind is turned."""
        for side, pairs in () if self._body is None else self._body[1].items():
            for t, m in zip(pairs, self._body[0][side].moves(self._upper(turn, stands), stands[1] if side is None else back)):
                write(t.node, "value", tuple(map(fold, m)))

    def _upper(self, turn: Turn, stands: tuple) -> Placed:
        """The upper end of the neck, which goes with the head."""
        x, y = self._stand.neck.tolist()
        return Placed(x + turn.x, y + turn.y, stands[0])

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0] and self._body is not None:
            for h in self._body[2]:
                bent_by(h, h._bent.to(self))

    def _lies(self, how) -> tuple:
        return "body", how[1] or "body"

    def _stuff(self, path) -> str | None:
        """Of what it stands on, what has a colour of the head itself is skin: the neck, and not the coat."""
        heads = [h for f in self._faces() for h in outlines(f._skin) if h._bent is not None and h._bent.how[0] == "art" and h._bent.how[1][2] != "body"]
        if any(alike(path, h) for h in heads):
            return "skin"
        has = tuple((id(h.node), id(h.node.fill_paint), *(id(v) if isinstance(v, X.Expr) else v for v in h.node.base("fill_color"))) for h in (*heads, *self._below()))
        if self._neck is None or self._neck[0] != has:
            self._neck = has, *self._find_neck(heads)
        _, neck, skin = self._neck
        if neck and (any(h is path for h in neck) or shades(tone(path), skin) and paints(neck[0], painted_at(path)).all()):
            return "skin"

    def _find_neck(self, heads: Sequence) -> tuple[list, np.ndarray | None]:
        """Of what it stands on the neck, which each view of a head has again: the one that goes up the highest behind the jaw, in the colour of the
        head or a shade of it. None where the head is drawn in one with it. And that colour."""
        if not heads:
            return [], None
        skin, foot, (M, t) = tone(largest(heads)), self._stand.collar, place_of(self)
        along = (foot + np.linspace(0, 2.5, 126)[:, None] * (self._stand.neck - foot)) @ M.T + t  # from its foot, .5 to 1 by the jaw, and on behind that
        if self._body is None and any(paints(h, along[5:12]).any() for h in heads):
            return [], skin
        up = [(int(np.flatnonzero(there).max()), h) for h in self._below() if shades(tone(h), skin) and (there := paints(h, along)).any()]
        high = max((k for k, _ in up), default=0)
        return [h for k, h in up if k == high] if high > 32 else [], skin

    def _below(self) -> list:
        """The paths of what it stands on."""
        return [] if self._body is None else list(self._body[2])

    def _rims(self, turns: Sequence[float]) -> list[np.ndarray]:
        """What is firm of the head, all along its outlines, as one sees it turned to each of `turns`; in its own coordinates."""
        said, maps, out = self._value((ALONE, ("number", "turn"))).node.read("value", 0), {}, []
        self._settle()
        for yaw in turns:
            them = self._nearest_to(yaw)._firm()
            values = dict.fromkeys(v for h, _ in them for _, vs in h.node.terms[1:] for v in vs)
            values = dict(zip(values, now([*values], f"the outline of {self!r}", instead={said.owner: float(yaw)}).tolist()))
            rows = []
            for h, on in them:
                (rest, _), *terms = h.node.terms
                p = sum((np.asarray(m, float) @ np.reshape([values[v] for v in vs], (-1, 2)) for m, vs in terms), np.asarray(rest, float))
                M, t = maps[id(h)] = maps.get(id(h)) or map_of(h, self)
                rows.append(p[on] @ M.T + t)
            out.append(np.concatenate(rows))
        return out

    def _faces(self) -> Sequence["Face"]:
        """The drawings of its head."""
        return self,

    def _sheet(self, name) -> Sheet:
        way, pairs = (of[None if name == "body" else name] for of in self._body[:2])
        return Sheet(way, [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs], [way.moved(*p) for p in self._body_poses()], way.over)

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        self._settle()
        way, pairs = (of[how[1]] for of in self._body[:2])
        return points + way.weights(points) @ now([v for t in pairs for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)

    def _collar_now(self, m) -> Placed:
        """Where the collar stands and how it is turned, in the face's coordinates."""
        x, y = map(float, self._collar)
        if self._carried_by is None or m is np:
            return Placed(x, y, 0.0)
        body, head, M, t = self._carried_by
        # Its place on the head's joint as the figure was drawn, where the body has taken that, and back into the head as it now stands.
        (bx, by, ba), (hx, hy, ha) = ((n.read("translation", 0), n.read("translation", 1), n.read("angle")) for n in (body.node, head.node))
        (ox, oy), (px, py) = (j.rig._rest(j.name) for j in (body, head))
        qx, qy = (float(v) for v in M @ (x, y) + t + (px - ox, py - oy))
        c, s = X.cos(ba), X.sin(ba)
        dx, dy = bx + c * qx - s * qy - hx, by + s * qx + c * qy - hy
        c, s = X.cos(ha), X.sin(ha)
        dx, dy = c * dx + s * dy - float(t[0]), c * dy - s * dx - float(t[1])
        (a, b), (d, e) = np.linalg.inv(M).tolist()
        return Placed(a * dx + b * dy, d * dx + e * dy, (ba - ha) * (1.0 if np.linalg.det(M) > 0 else -1.0))

    # -- in a figure -----------------------------------------------------------------------
    def _stand_on(self, body: Place, head: Place) -> None:
        """The collar goes with the joint that the head's hangs from."""
        if self._body is not None:
            raise ValueError(f"{self!r} has a body of its own, and the figure is one: make it without `body=`, its neck drawn with it down to a `collar=`")
        self._carried_by = body, head, *place_of(self)
        self._unsettled = True

    def _settle(self) -> None:
        """The collar goes with the figure, and so does a hand it looks at, so what was said of that comes first."""
        among = self._itself.__dict__.get("_among")
        if among is not None and (figure := among.rig) is not None:
            figure._settle()
        super()._settle()

    # -- the body it is on ------------------------------------------------------------------
    @property
    def _whose(self):
        """The figure whose head it is, where its body answers what the head does (`answering`)."""
        among = self._itself.__dict__.get("_among")
        rig = None if among is None else among.rig
        return rig if rig is not None and rig._answers_now() else None

    def _all_said(self) -> dict:
        rig = self._whose
        return super()._all_said() if rig is None else {**super()._all_said(), **{c: t for c, t in rig._said.items() if is_answer(c)}}

    def _value(self, control) -> ValueTracker:
        return self._whose._value(control) if control[0] == ANSWERS else super()._value(control)

    def get_pose(self) -> Pose:
        pose = super().get_pose()
        return Pose({c: v for c, v in pose.items() if c[0] != ANSWERS}, pose.of, pose.figure)

    def _starts(self, poses: Sequence[Pose]) -> Pose:
        start = super()._starts(poses)
        if self._whose is not None:
            start._says.update(self._pose_of([c for c in self._all_said() if c[0] == ANSWERS])._says)
        return start

    def _acts_with(self, act, state):
        rig = self._whose
        return super()._acts_with(act, state) if rig is None else rig._with_its_head(act, state)

    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, beside=None, **how) -> dict:
        out = super()._ways_through(keys, start, **how)
        return out if beside is None else {**out, **beside.ways(out)}

    def _calls(self, name: str) -> str:
        """What a figure's poses call `name` of it, in its own."""
        return name if name in self._controls.drawings or name in (GAZE, FELT) else ALONE


class Face(Acting):
    """A head that turns and a face that acts: `face = P.Face(skull, ears, eyes=..., brows=..., mouth=...)`, then
    `face.animate.set("happy")`, `face.animate.set(turn=.3, mouth={"oh": .6})`, `face.animate.look_at(bird)`.

    The drawings are of the head without its features, from the back to the front. `eyes` and `brows` say for the "left" side and the
    "right" (the character's own, its right one on the left of the picture) where the features lie at rest: an eye by its middle and its width
    and height, `((x, y), (w, h))`, or by eight places, five over the upper lid from the outer corner to the inner one and three along the lower;
    a brow by five places from its outer end; `mouth` by three places or more from the picture's left to its right. Each may be a part of a
    drawing instead. A brow is then that drawing, a shape or a line, bent; an eye and a mouth take its places and give way to ones that open
    and close.

    **A feature of several drawings**, `mouth=P.Drawings({"rest": closed, "smile": smile, "oh": oh})`, or the same for one side's eye or brow, each drawn where it lies on the head: one is
    seen at a time, which is the one that comes nearest to what a pose, an expression or a feeling says, and no change of it is so short that it flickers. What they are called
    says when: "smile", "frown", "oh" and the other shapes of a face, `"shut"` of an eye that blinks, and any name of your own, which a pose may say.

    `round`: the form the head has, `((x, y), width, height)`; its drawings' box unless given. `view`: how far it is turned in the drawing, one
    angle to positive x or (aside, up); from where its eyes are unless given. That is its `turn` as long as nobody says another: **0 is at us**,
    of a face as of a `P.Head`, however it is drawn. `nose` stands out of the form, `neck` is the place it turns about,
    and `chin` goes down as the mouth opens.

    **What it stands on.** `body`: the neck and the shoulders, drawn by themselves from the front, the neck going on up behind the jaw. The head then
    has none, and as it turns and nods its neck stays as long and as thick as it is drawn. `collar`: the neck's foot, the place that stays; or it says
    so of a head whose neck and shoulders are drawn in one with it. The head goes round it on an arc: `bends`, .5, is how much of a nod and a tilt is in the
    neck. The shoulders come after a large turn, a small one hardly: by `follows` of it, .3; 0 leaves them where they are. On a figure they are the figure's.

    A head drawn from the side has one eye and its brow, `eyes={"right": ...}, brows={"right": ...}`, and `mouth` goes from its corner to the edge
    of the face; one from behind has none, and says its `view`, 3.14. What an expression says of what isn't there shows nothing. `P.Head` makes one
    head of several such views, which turns all the way.

    `ink`: colours, gradients and lines of the features, any fields of `Ink` (`{"iris": "#3a6a4a", "lash": .1}`); `shapes`: more shapes for "eyes", "brows" or
    "mouth", or others in place of the usual; `expressions`: more of them, by name, as poses. `alive`: it blinks by itself, 1 as people do."""

    _TYPE = "Face"

    def __init__(self, *art, eyes: Mapping | None = None, brows: Mapping | None = None, mouth=None, round=None, view=None, nose=None, chin=None, neck=None, collar=None,
                 body: Mobject | None = None, follows: float = ALONG, bends: float = BENDS, ink: Ink | Mapping | None = None, shapes: Mapping | None = None, expressions: Mapping | None = None, alive: float = 0.0,
                 key: str | None = None, **layer):
        art, eyes, brows = [m for m in art if m is not None], eyes or {}, brows or {}
        self._given = {"eyes": eyes, "brows": brows, "mouth": mouth}
        ink = _ink(ink, eyes)
        self._own_marks = {}  # the features that are several drawings: these by their names
        eyes, brows = ({s: self._wears(f"{s} {what}", v) for s, v in given.items()} for what, given in (("eye", eyes), ("brow", brows)))
        mouth = self._wears("mouth", mouth)
        places = {"eyes": {s: _eye(eyes[s], s) for s in eyes}, "brows": {s: _brow(brows[s], s) for s in brows}, "mouth": None if mouth is None else _mouth(mouth)}
        self.form = _form(art, places, round, view, nose, neck)
        own = {f"{s} brow": _drawn(brows[s]) for s in brows if isinstance(brows[s], Mobject)}
        self.features = Features(self.form, **places, ink=ink, shapes=shapes, own=own)
        self.features.wear({part: tuple(them) for part, them in self._own_marks.items()})
        rx, ry, _ = self.form.radii
        self._mouth_at = None if mouth is None else self._mouth_from(self.form.front(places["mouth"]), eyes)
        self._chin = np.array(tuple(chin)[:2], float) if chin is not None else self.form.seen([(0.0 if mouth is None else self._mouth_at[0], -.88 * ry)])[0]
        self._lips = None if self.features.opens is None else np.array(places["mouth"])[:: 1 if "right" in eyes else -1]  # from the corner of the mouth to its front
        self._lowest = self._chin if chin is not None else self.form.seen([(0.0 if self._mouth_at is None else self._mouth_at[0], -.97 * ry)])[0]
        self._linings: list = []  # what is seen of the inside of its hair, each with how much it is there
        self._stand = None if collar is None and body is None else Stand(self.form.neck, collar, half=rx, view=self.form.view, follows=follows, bends=bends)
        self._ways: dict = {}  # how a drawing is bent: the way, its values, and what comes after in it
        self._bending: list = []
        self._art: dict[tuple, list] = {}  # the paths bent in each way: how each is cut, the map to its coordinates, and what it was drawn as
        self._pairs: dict = {}
        self._pieces: dict[str, list] = {}  # by whose values they take: the path, its matrix, its points at rest
        self._eyes_at = np.mean([self.form.front(p).mean(0) for p in places["eyes"].values()] or [(0.0, .1 * ry)], axis=0)
        self._head = None  # the `turnaround.Head` that this is one view of
        self._as = None  # and how it is bent, as that or by itself, the `view.View`
        self._own_as: tuple | None = None  # what is worked out of the drawing for that, and of which paths
        self._laid_on = 0  # how many drawings have been laid on it
        yaw, pitch = map(float, self.form.view)
        self._far, self._edge_at = BEFORE * 2 * float(rx), _edge(self.form, places)
        self._round_by = held_to(yaw, self._edge_at, .55), (pitch - .4, pitch + .4)
        self._acts(self.features, expressions or {}, self.form.centre, self.form.radii, self.form.seen([self._eyes_at])[0], alive, turn=yaw, nod=pitch)
        super().__init__(key=key, **layer)
        for what in ("eyes", "brows"):
            for m in given.values() if isinstance(given := self._given[what], Mapping) else ():
                _taken_out(m)
        _taken_out(mouth)
        self._given = None
        self._behind, self._under, self._skin, self._drawn_on, self._front = (_plain() for _ in range(5))
        super().add(self._behind, self._under, self._skin, self._drawn_on, self._front)
        self._middle = self._middles(places)  # in the head's space
        self._known = self._middle | self._others(places)
        for n in self._middle:
            self._places[n] = Spot(self, n, self._rest(n))
        self._bind()
        self._draw_features()
        if body is not None:
            self._put_body(body, [(self._under, np.eye(2), np.zeros(2))])
        self._on_skin = self._way(1.0, None, None)  # how a drawing on the head itself is bent, there or not: light on the features goes by it
        self._ones = {part: self._put_on(them) for part, them in self._own_marks.items()}
        if art:
            self.add(*art)
        self._members_changed()
        self._settle()

    def __repr__(self) -> str:
        return f"<Face, {len(self.expressions)} expressions>"

    def _eyes_drawn(self) -> Sequence[float]:
        return self._eyes_at

    # -- features that are several drawings --------------------------------------------------
    def _wears(self, part: str, given):
        """A feature as it is given, or of several drawings the first, by which it has its place."""
        if not isinstance(given, Drawings):
            return given
        if given._row is not None or not all(isinstance(n, str) for n in given.names):
            raise ValueError(f"{part}: its drawings each have a name that says when it is seen, P.Drawings({{\"rest\": ..., \"smile\": ...}}), and stand in no row")
        if given.apart is None:  # which have the same points and are one drawing between them
            given._unpair()
        self._own_marks[part] = dict(given._given)
        return given._given[given.names[0]]

    def _put_on(self, them: Mapping[str, Mobject]) -> tuple:
        """Lays the drawings of a feature on the head: which of them is seen, held for all of a frame, and what that comes to."""
        shown, comes = self._own(Pair()), self._own(ValueTracker(0.0))
        for i, d in enumerate(them.values()):
            _taken_out(d)
            one = One(d)
            one.visible = X.eq(held(shown, comes), float(i))
            self._drawn_on.add(one)
            self._bend_art([one], self._on_skin)
        return shown, comes

    def _choose(self, pose: Mapping, blink) -> None:
        """Has the drawing seen that comes nearest to how much there is of each shape."""
        for part, (shown, comes) in self._ones.items():
            much, names = {}, [*self._own_marks[part]]
            for (p, what), v in pose.items():
                if p == part and what[0] == "drawing" and (n := nearest(what[1], names)) != names[0]:
                    much[n] = much.get(n, 0.0) + v
            if part.endswith("eye") and (n := nearest("shut", names)) != names[0]:
                much[n] = X.maximum(much.get(n, 0.0), blink)
            weighs = [1.0 - sum(much.values()), *(much.get(n, 0.0) for n in names[1:])]
            hold(shown, comes, heaviest([X.lift(v) for v in weighs]))

    def _change(self) -> dict:
        """One of its drawings takes another's place."""
        return dict.fromkeys(self._own_marks, 0.0)

    def _goes_to(self) -> tuple[tuple[float, float], tuple[float, float]]:
        return limits(self._itself)

    def _hand_over(self) -> None:
        super()._hand_over()
        for inside, shown in self._linings:  # its hair may have been painted with something else since
            inside.tie(self._front, shown)

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0]:
            self._head = None  # a head that is copied with its views says so after
            for h in (*self._bending, *(() if self._as is None else self._as.bending)):
                bent_by(h, h._bent.to(self))
            if self._as is not None and LATER and LATER[-1] is not None:
                LATER[-1].append(self)

    def _complete_copy(self, memo: dict) -> Callable | None:
        """An author's copy of one view, without the head, is the drawing alone again."""
        return self._alone if self._head is None else None

    def _alone(self) -> None:
        """What it was as one view of a head is no more, where it is in none."""
        if self._head is None or self._head() is None:
            self._head = None
            if self._as is not None and self._as.head is not None:
                self._as.undo()

    def _as_drawn(self, alone: bool = False):
        """What it is as a view by itself (`view.Own`), worked out anew where something else lies on the head than before. `alone`: it is all the head there is."""
        from .view import Own

        of = self._ways[self._on_skin][0], alone, *(drawn for *_, drawn in self._art.get(self._on_skin, ())), *(drawn for _, _, drawn, *_ in self._hair())
        if self._own_as is None or len(self._own_as[0]) != len(of) or any(a is not b for a, b in zip(self._own_as[0], of)):
            self._own_as = of, Own(self, alone)
        return self._own_as[1]

    def _hair(self) -> list[tuple]:
        """What is laid before the head, of all that is drawn on it: how far over it, the path, its outline in the head and what takes its own there."""
        return [(how[0], h, drawn, M, t) for how, them in self._art.items() if how[0] > 1 and not how[1] and how[2] != "body" for h, _, M, t, drawn in them if not self._inside(h)]

    def _view(self):
        """How it is bent (`view.View`)."""
        if self._as is None:  # more was laid on it since
            self._settle()
        return self._as

    def _let_go(self) -> None:
        """There is more or less of it from here on, or it is to be one view of a head."""
        if self._as is not None:
            self._as.undo()

    def _copied_late(self, new: "Face", memo: dict) -> None:
        head = new._head
        super()._copied_late(new, memo)
        new._head = head  # which has told it so already

    # -- what it is made of --------------------------------------------------------------
    def add(self, *mobjects, over: float = 1.0, behind: bool = False, loose: Spring | None = None, tips: Sequence | None = None,
            lined: bool | None = None, stiff: bool = False) -> "Face":
        """Lays more drawings on the head: `face.add(hair, over=1.3, loose=P.Spring(2.4, .3))`. `over`: how far out they lie, 1 on the face
        itself, under the features; more is before them, hair at 1.2 to 1.35, a hat, glasses at 1.05, and goes round farther as the head
        turns. `behind`: they are drawn behind the head and lie on its far side, which goes the other way. `loose`: what stands out from the head comes after it on a spring, its tips most;
        `tips` says how much by place, `[((x, y), 1), ((x, y), 0), ...]`. `stiff=True`: it doesn't bend with the head's form, as glasses, a badge or a comb don't, but turns and is
        foreshortened as one flat piece that lies on it.

        Behind the head one sees the inside of its hair, in the dark, where the locks before it part: it is made of the hair's drawing, of anything
        `loose` that goes round the head, and is there, fades and is painted as that is. `lined=False`: nothing is seen there, or what you draw yourself, `behind=True`; True: of anything."""
        parts = [m for m in mobjects if not getattr(m, "_VALUE", False)]
        if not parts:
            return super().add(*mobjects)
        self._assert_valid_submobjects(parts)
        if self._head is not None:
            raise ValueError(f"{self!r} is one view of a head already: add {parts[0]!r} to it before, `side.add(hair, over=1.3)`, then `P.Head(front, side)`")
        if odd := next((h for m in parts for h in m.get_family() if isinstance(h, Posed)), None):
            raise ValueError(f"{odd!r} moves by itself and can't be bent besides: put it on the figure, `rig.add(..., on=\"head\")`")
        if loose is not None and not isinstance(loose, Spring):
            raise TypeError(f"loose: it comes after on a P.Spring(frequency, damping_ratio), not {loose!r}")
        if not over > 0:
            raise ValueError(f"over: how far out it lies, 1 on the face itself, not {over!r}")
        if stiff and loose is not None:
            raise ValueError("stiff: what doesn't bend has no tips that come after it: add it without loose=")
        lined = loose is not None and over > 1 and not behind if lined is None else lined
        M, t = place_of(self)
        self._let_go()
        inside = lining(parts, [self._skin], float(self.form.radii[0]) * math.sqrt(abs(np.linalg.det(M))), lambda p: self._is_head((p - t) @ np.linalg.inv(M).T)) if lined else None
        for m in parts:
            _taken_out(m, but=self)
        if self._stand is not None and self._body is None and over == 1 and loose is None:
            self._stands_wider(parts)
        (self._behind if behind else self._skin if over == 1 and loose is None else self._front).add(*parts)
        middle = None
        if stiff:
            points = np.concatenate([pts @ m_.T + t_ for m in parts for h in outlines(m) for (_, pts), (m_, t_) in ((outline_of(h), map_of(h, self)),)])
            middle = (points.min(axis=0) + points.max(axis=0)) / 2
        self._bend_art(parts, how := self._way(float(over), loose, tips, behind, stiff=middle))
        if inside is not None and inside.shapes:
            self._behind.add_to_back(*inside.shapes)
            self._bend_art(inside.shapes, how)
            self._linings.append((inside, self._own(ValueTracker(1.0))))
            inside.tie(self._front, self._linings[-1][1])
        return self

    def remove(self, *mobjects) -> "Face":
        """Takes off what was laid on it, and what one sees of the inside of that."""
        self._let_go()
        for m in mobjects:
            for among in (self._behind, self._skin, self._front):
                if any(m is x for x in among):
                    among.remove(m)
                    self._art = {how: [a for a in them if not any(a[0] is h for h in outlines(m))] for how, them in self._art.items()}
                    break
            else:
                super().remove(m)
        for inside, _ in self._linings:
            if not any(p is x for p in inside.parts for among in (self._behind, self._skin, self._front) for x in among):
                self._behind.remove(*(s for s in inside.shapes if any(s is x for x in self._behind)))
        self._unsettled = True
        return self

    def _is_head(self, points: np.ndarray) -> np.ndarray:
        """Which places of the drawing are of the head and not of a neck and shoulders drawn in one with it."""
        p = (points - self.form.centre) / self.form.radii[:2]
        return (points[:, 1] > self.form.neck[1]) | (p[:, 0] ** 2 + p[:, 1] ** 4 < 1)

    def _firm(self) -> list[tuple]:
        """The drawings of the head itself and of what is fast on it, each with which of its points are the head's and no neck's that is drawn in one with it."""
        ways, art = (self._ways, self._art) if self._as is None else (self._as.ways, self._as.art)
        them = [(h, np.asarray(shape.points, float)) for how, of in art.items() if ways[how][2] is None and how[2] != "body" for h, shape, *_ in of if not self._inside(h)]
        return [(h, np.ones(len(p), bool) if self._stand is None else self._is_head(p)) for h, p in them]

    def _nearest_to(self, yaw: float) -> "Face":
        return self

    def _is_body(self, points: np.ndarray) -> bool:
        """Whether a drawing is of a neck and shoulders alone."""
        return points[:, 1].max() < self.form.centre[1] - .25 * self.form.radii[1] and points[:, 1].min() < self._stand.collar[1]

    def _stands_wider(self, parts: Sequence[Mobject]) -> None:
        """Shoulders that join turn as far as they go, and so does what lies on them already."""
        drawn = [pts @ M.T + t for m in parts for h in outlines(m) for (_, pts), (M, t) in ((outline_of(h), map_of(h, self)),)]
        if not drawn or not self._stand.on(np.concatenate(drawn)):
            return
        self._let_go()
        for how, (way, pairs, late) in self._ways.items():
            if isinstance(way, UnderJaw) or how[2] == "body":
                self._ways[how] = way, pairs, late = self._stand.below() if how[2] == "body" else self._stand.under(way.first, self._lowest), pairs, late
                again, self._art[how] = self._art.get(how, []), []
                for h, shape, M, t, drawn in again:
                    self._bends(h, how, replace(shape, weights=way.weights(shape.points)), M, t, drawn)

    def _bend_art(self, parts: Sequence[Mobject], how: tuple) -> None:
        """Has drawings that are laid on it already bend in the way `how`."""
        for m in parts:
            self._laid_on += 1
            paths = [(h, *outline_of(h), h.node.widths, *map_of(h, self)) for h in outlines(m)]
            paths = [(h, Outline(verbs, pts @ M.T + t, widths, self._laid_on), M, t) for h, verbs, pts, widths, M, t in paths]
            # All of a drawing goes one way, or what lies side by side in it would come apart.
            body = isinstance(self._ways[how][0], UnderJaw) and paths and self._is_body(np.concatenate([drawn.points for _, drawn, *_ in paths]))
            how_ = self._way(how[0], None, None, how[1], body=True) if body else how
            for (h, drawn, M, t), shape in zip(paths, self._cut([drawn for _, drawn, *_ in paths], self._ways[how_][0], self._poses(how_))):
                self._bends(h, how_, shape, M, t, drawn)
                self._bending.append(h)
        self._unsettled = True

    def _cut(self, drawn: Sequence["Outline"], way, poses: Sequence) -> list[Bendable]:
        """Outlines cut to be bent in a way, as far as these poses of it take them."""
        return bendables([(d.verbs, d.points) for d in drawn], way, moves=[way.moved(*p) for p in poses], tolerance=min(TOLERANCE, float(max(self.form.radii)) / 10800))

    def _bends(self, h: Mobject, how: tuple, shape: Bendable, M: np.ndarray, t: np.ndarray, drawn: "Outline") -> None:
        """Has a path bend by the values of the way `how`."""
        bend(h, Bent(self, ("art", how), M, t), shape, shape.weights, [(v.node.read("value", 0), v.node.read("value", 1)) for v in self._ways[how][1]])
        self._art.setdefault(how, []).append((h, shape, M, t, drawn))

    def _way(self, over: float, loose, tips, behind: bool = False, body: bool = False, stiff=None) -> tuple:
        """`body`: of a neck and shoulders alone, which lie on it; `stiff`: the middle of what doesn't bend."""
        how = over, behind, "body" if body else ("stiff", len(self._ways)) if stiff is not None else None if loose is None else len(self._ways)
        if how in self._ways:
            return how
        form = self.form if over == 1 and not behind else self.form.larger(over, FAR if behind else 1.0)
        if stiff is not None:
            form = form.stiff(stiff)
        if loose is not None:
            way = Later(form, tips) if tips is not None else Tips(form, self.form)
        else:
            way = form
        late = None if loose is None else self._late(loose)
        way = Added(way, Pull(self._chin, .42 * self.form.radii[0]))
        if body:
            way = self._stand.below()
        elif loose is None and self._stand is not None and (behind or self._body is None):  # a hood behind a head lies on the shoulders
            way = self._stand.under(way, self._lowest)
        self._ways[how] = way, [self._own(Pair()) for _ in range(len(way))], late
        self._unsettled = True
        return how

    def _poses(self, how) -> list:
        """Poses at the ends of what the drawing is good for, for which its curves are cut."""
        return [self._pose(how, turn, (0.0, -open_ * .1 * self.form.radii[1]))[0] for turn, open_ in zip(POSES, (0, 0, 0, 1, 1, 1))]

    def _pose(self, how, at: Sequence[float], jaw: tuple) -> tuple[tuple, Turn]:
        """One in numbers, by the head's turn, its nod and its tilt, and how far its chin goes; and the turn with the way its neck carries it."""
        (yaw, pitch, roll, *_), (way, _, late), turn = at, self._ways[how], Turn(*at)
        if isinstance(way, UnderJaw) or how[2] == "body":
            (x, y), upper, round_ = self._stand.poses(yaw, pitch, roll)
            below, turn = (upper, (self._collar_now(np), round_)), turn._replace(x=x, y=y)
            return below if how[2] == "body" else ((turn, jaw), below), turn
        return ((turn, Turn(1.4 * yaw, 1.4 * pitch, roll + .3)) if late is not None else turn, jaw), turn

    @staticmethod
    def _mouth_from(places: np.ndarray, eyes: Mapping) -> np.ndarray:
        """The middle of the mouth: seen from the side, at the edge of the face."""
        return places.mean(0) if len(eyes) != 1 else places[-1 if "right" in eyes else 0]

    def _middles(self, places) -> dict:
        f = self.form
        self._in_sight = {f"{s} eye" for s in places["eyes"]}  # what is seen in this view: the other eye is where it is on the far side
        out = {f"{s} eye": f.lifted([f.front(p).mean(0)])[0] for s, p in places["eyes"].items()}
        for a, b in (SIDES, SIDES[::-1]):
            if len(places["eyes"]) == 1 and f"{a} eye" in self._in_sight:
                out[f"{b} eye"] = out[f"{a} eye"] * (-1, 1, 1)
        if self._mouth_at is not None:
            out["mouth"] = f.lifted([self._mouth_at])[0]
            self._in_sight.add("mouth")
        if f.raised:  # where somebody has said it
            out["nose"] = f.weights([f.centre + f.raised[0][0]])[0, :3]
        return out | {"chin": f.lifted(f.front([self._chin]))[0]}

    def _others(self, places) -> dict:
        """Places besides these by which two views are laid on each other (`meets`): where the mouth ends, seen from the side at
        one end alone, for at the other it goes on."""
        out = {}
        if self._mouth_at is not None:
            ends = self.form.lifted(self.form.front(places["mouth"]))[[0, -1]]
            out |= {f"{side} corner": at for side, at in zip(SIDES[::-1], ends) if len(places["eyes"]) != 1 or side in places["eyes"]}
        return out

    def _draw_features(self) -> None:
        f, inner = self.features, {}
        self._rest_values = f.values({}, m=np)
        if f.opens is not None:
            self._skin.set_clip(self._piece(f.opens))
        for p in f.pieces:
            if p.inside is None:
                self._drawn_on.add(self._piece(p))
                continue
            if p.inside not in inner:
                inner[p.inside] = _plain(clip=self._piece(next(q for q in f.pieces if q.name == p.inside)))
                self._drawn_on.add(inner[p.inside])
            inner[p.inside].add(self._piece(p))

    def _outline_of(self, p: Piece) -> tuple:
        """By whose values a piece of a feature goes; its outline as cubics (`_as_cubics`); its matrix, and its points at rest."""
        whose = p.part if isinstance(p.draws, Alike) else f"{p.part} look"
        verbs, outline, own, breaks = _as_cubics(bytes(np.asarray(p.draws.verbs, np.uint8)))
        matrix = np.concatenate(p.draws.columns, axis=1) if isinstance(p.draws, Alike) else p.draws.columns
        matrix = np.c_[matrix, np.ones(len(matrix))]
        return whose, verbs, outline, own, breaks, matrix, matrix @ np.array(self._rest_values[whose], float)

    def _piece(self, p: Piece) -> VMobject:
        whose, verbs, outline, own, breaks, matrix, rest = self._outline_of(p)
        h = VMobject(fill_color=p.colour, fill_opacity=p.filled, stroke_width=0)
        if p.line is not None:
            h.set_stroke(p.line.colour, p.line.width / STROKE_WIDTH_UNIT, p.line.opacity)
            h.node.cap, h.node.join = p.line.cap, p.line.join
        if p.share != 1:
            h.node.light_share = p.share, 1.0
            if self.features.opens is None:  # else the edge of the face is open, and the light comes in from before it
                h.node.light_opening = float(self.features._size[p.part].min()) / 2
        h._set_points(np.c_[own @ rest, np.zeros(len(own))], breaks=breaks)
        self._pieces.setdefault(whose, []).append((h, verbs, outline @ matrix, outline @ rest, p.name))
        self._bending.append(h)
        return h

    def __getitem__(self, name):
        """`face["left eye"]`, `face["mouth"]`, `face["chin"]`: a place to follow; `face["left eye iris"]`, `face["teeth"]`: what is drawn there."""
        if isinstance(name, str):
            if name in self._places:
                return self._places[name]
            if found := next(self._called(name), None):
                return found
        return super().__getitem__(name)

    def _called(self, name: str | None = None) -> Iterator[VMobject]:
        """What draws the features, or a piece of them."""
        return (h for among in (self._pieces if self._as is None else self._as.pieces).values() for h, *_, called in among if name is None or called == name)

    def _before_edit(self, via: Mobject) -> None:
        if self._itself._head is not None:
            raise ValueError(f"{self!r} is one view of a head: say it of the head, `head.set(\"happy\")`, and every view of it does so")
        super()._before_edit(via)

    def _settle(self) -> None:
        """A view of a head does what that does."""
        real = self._itself
        head = None if real._head is None else real._head()
        if head is None:
            real._alone()
            if real._as is None:
                from .view import Kept, View

                View(real, real._as_drawn(True), Kept(), None).goes_toward((), {})
            return super()._settle()
        head._unsettled, real._unsettled = head._unsettled or real._unsettled, False
        head._settle()

    # -- what follows from that ------------------------------------------------------------
    def _rest(self, name: str) -> tuple[float, float]:
        return tuple(map(float, self.form.at([(self._middle if self._as is None else self._as.own.middle)[name]])[0]))

    def _write_out(self) -> None:
        does, (yaw, pitch) = self._decide(), self.form.view
        turned, nods, roll = does.turn[:3]
        # On from where it is drawn.
        turn, stands = self._standing(Turn(*(fold(v - at) if at else v for v, at in ((turned, yaw), (nods, pitch))), roll), turned, nods)
        does = does._replace(turn=turn, stands=stands, tall=fold(does.tall * self._as.tall), lean=fold(leaning(turned, nods, roll) - leaning(yaw, pitch, 0.0, math)))
        self._turn_body(turn, stands)
        self._choose(pose := self._shapes(), does.blink)
        self._as.lay(does, pose, lambda late: self._later(does.turn, late))
        self._as.bend_features()
        self._as.swing(does)
        self._as.go((), does.lean)

    def _tie_linings(self) -> None:
        for inside, shown in self._linings:
            inside.tie(self._front, shown)

    def _feature_values(self, values: Mapping[str, Sequence[tuple]]) -> Iterator[tuple[str, list[int]]]:
        """Writes the values of the features, and gives for each which of its are any."""
        for whose, vals in values.items():
            live = []
            for c, (v, r) in enumerate(zip(vals, self._rest_values[whose])):
                m = tuple(fold(a - float(b)) for a, b in zip(v, r))
                if all(isinstance(a, float) and abs(a) < 1e-15 for a in m):
                    continue
                if (whose, c) not in self._pairs:
                    self._pairs[whose, c] = self._own(Pair())
                write(self._pairs[whose, c].node, "value", m)
                live.append(c)
            yield whose, live

    def _pose_ways(self, ways: Mapping[tuple, tuple], does: Does, jaw: tuple, later: Callable[[Mapping], Turn]) -> None:
        """Writes the values by which what is laid on it is bent."""
        turn = does.turn
        for how, (way, pairs, late) in ways.items():
            if isinstance(way, UnderJaw) or how[2] == "body":
                below = self._upper(turn, does.stands), (self._collar_now(X), does.stands[1])
                pose = below if how[2] == "body" else ((turn, jaw), below)
            else:
                pose = (turn, later(late)) if late is not None else turn, jaw
            for t, m in zip(pairs, way.moves(*pose)):
                write(t.node, "value", tuple(map(fold, m)))

    def _place_spots(self, middle: Mapping[str, np.ndarray], does: Does, jaw: tuple) -> None:
        for n, (x, y) in zip(middle, self.form.at(list(middle.values()), does.turn, X)):
            if n == "chin":
                x, y = x + jaw[0], y + jaw[1]
            write(self._places[n].node, "translation", (fold(x), fold(y), 0.0))
            write(self._places[n].node, "angle", fold(does.lean))

    def _lies(self, how) -> tuple:
        """A face is one body, hair and all, and its features lie on the head's own way of bending. What it stands on is another, on which it throws
        its shadow, but where the two are one drawing."""
        whose, k = how
        if whose == "body":
            return super()._lies(how)
        return "body" if whose == "art" and k[2] == "body" else "face", k if whose == "art" else self._on_skin

    def _below(self) -> list:
        return super()._below() + [h for how, them in self._art.items() if how[2] == "body" for h, *_ in them]

    def _by_itself(self, how) -> Sequence | None:
        """Its features move on the head."""
        whose, view = how[0].removesuffix(" look"), self._view()
        if whose in ("art", "body"):
            return None
        if whose not in view.comes:
            view.comes[whose] = view.comes_to(whose)
        return view.comes[whose]

    def _inside(self, path) -> bool:
        """Whether it is of the inside of its hair, which nobody drew."""
        return any(path is s for inside, _ in self._linings for s in inside.shapes)

    def _throws(self, path) -> bool:
        """The inside of its hair lies under that and throws nothing."""
        return not self._inside(path) and path is not self._view().cut

    def _layer(self, path) -> Laid | None:
        """What is laid before the head lies over it and its features, hair over a brow. Behind the head, and on what it stands on, are no layers."""
        what, how = path._bent.how
        if what == "body" or what == "art" and (how[1] or how[2] == "body" or not self._throws(path)):
            return None
        how = how if what == "art" else self._on_skin
        return Laid(how, max(how[0] - 1, 0.0) * float(self.form.radii[2]), how == self._on_skin)

    def _overhang(self) -> float:
        return CHIN * float(self.form.radii[0])

    def _ridges(self, holds: Callable) -> list:
        """The jaw over the neck, of a head that is one drawing with that: what a neck of its own takes is the head's outline (`_overhang`). A
        nose throws none: the light's border runs down it by itself."""
        neck, (a, b), r = float(self.form.neck[0] - self.form.centre[0]), map(float, self.form.radii[:2]), JAW * float(self.form.radii[0])
        if not holds(self.form.centre + (neck, -1.1 * b)):
            return []
        along = [min(max(neck + k * a, r - a), a - r) for k in (-.5, 0.0, .5)]
        return [[(*(self.form.centre + (x, -(b - r) * (1 - (x / (a - r)) ** 2) ** .5)), r, JAW_UP * r) for x in along]]

    def _stuff(self, path) -> str | None:
        """Skin on the head itself and its features; before it, behind it and what is loose: hair."""
        what, how = path._bent.how
        if what == "body" or what == "art" and how[2] == "body":
            return super()._stuff(path)
        return "skin" if what != "art" or how == (1.0, False, None) and not self._inside(path) else "hair"

    def _swells(self, path) -> bool:
        """Eyes, brows and a mouth are painted on the head."""
        return not any(path is h for h in self._called())

    def _relief(self, points: np.ndarray) -> np.ndarray:
        """What stands out of a head and what lies deep in it, for light: the nose, the eyes' hollows, the cheeks beside the mouth."""
        r, out = float(self.form.radii[0]), np.zeros(len(points))
        parts = [(self.form.centre + at, min(high, NOSE * r), wide) for at, high, wide in self.form.raised]
        eyes = {n: np.array(self._rest(n)) for n in self._middle if n.endswith("eye") and n in self._in_sight}
        mouth, chin = (np.array(self._rest(n if n in self._middle else "chin")) for n in ("mouth", "chin"))
        for n, at in eyes.items():
            parts += [(at, -.10 * r, .20 * r), (at + .62 * (mouth - at) + .30 * (at - mouth) * (1, 0), .07 * r, .24 * r)]
        for at, high, wide in (*parts, (chin, .05 * r, .16 * r)):
            out += high * np.exp(-((points - at) ** 2).sum(1) / (2 * wide * wide))
        return out

    def _sheet(self, how) -> Sheet:
        if how == "body":
            return super()._sheet(how)
        return self._view().sheet(how)

    def _over(self, way) -> Callable:
        """What turns away goes behind what is nearer, and a neck behind all of its head."""
        up = getattr(way, "over", None)

        def over(p) -> np.ndarray:
            out = -np.linalg.norm((p - self.form.centre) / self.form.radii[:2], axis=1)
            return out if up is None else out + 8 * up(p)

        return over

    def _lamp(self, how) -> Callable[[Sequence, bool], tuple] | None:
        return self._view().lamp(how)

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """Points of a drawing of it, at this line of the script."""
        self._settle()
        whose, k = how
        if whose == "body":
            return super()._posed(how, points, path)
        return self._as.posed(how, points, path)

    def _moved(self, path) -> np.ndarray | None:
        self._settle()
        return self._as.moved(path) if self._as.beside and path._bent.how[0] == "art" else None


@dataclass(frozen=True)
class Outline:
    """A path as it was drawn, in the coordinates of the face it is laid on, with the widths of its line where these differ, and the number of the drawing it is of."""

    verbs: np.ndarray
    points: np.ndarray
    widths: np.ndarray | None
    part: int


class Tips(Later):
    """What lies on `way` and stands out from the head comes after: nothing of it well inside of the form `head`, all of it well outside."""

    def __init__(self, way, head: Form):
        self.way, self.head = way, head

    def _shares(self, points) -> tuple[np.ndarray, np.ndarray]:
        p = (np.asarray(points, float).reshape(-1, 2) - self.head.centre) / self.head.radii[:2]
        r2 = np.maximum((p * p).sum(1), 1e-12)
        r = np.sqrt(r2)
        u = np.clip((r - .82) / .75, 0, 1)
        return u * u * (3 - 2 * u), (6 * u * (1 - u) / .75 / r)[:, None] * p / self.head.radii[:2]


def _edge(form: Form, places: Mapping) -> float:
    """How far round a head that has both its eyes shows all of the second one and of its mouth; inf for one that is seen from the side."""
    if form.side:
        return math.inf
    x, _, z = form.lifted(form.front(np.concatenate([*places["eyes"].values(), *([] if places["mouth"] is None else [places["mouth"]])]))).T
    return min(ASLANT, math.pi / 2 - .1 - float(np.arctan2(np.abs(x), z).max()))


def held_to(at: float, edge: float, much: float) -> tuple[float, float]:
    """The turns to which a gaze takes a head that is drawn at `at`: `much` each way, and past its `edge` no farther than it is drawn."""
    return max(at - much, min(at, -edge)), min(at + much, max(at, edge))


def _faces(said, more, least: float, most: float):
    """How far round a head is that the pose has at `said` and a gaze takes `more` from there: the gaze no farther than the drawing goes."""
    low, high = (min(said, least), max(said, most)) if isinstance(said, float) else (X.minimum(said, least), X.maximum(said, most))
    return X.clip(said + more, low, high)


def _smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def _plain(clip=None) -> Layer:
    """A group with a node of its own that isn't a picture of its own."""
    out = Layer(clip=clip)
    out.node.isolate = False
    return out


@functools.lru_cache(256)
def _as_cubics(verbs: bytes) -> tuple[np.ndarray, np.ndarray, np.ndarray, tuple]:
    """An outline as cubics alone, whatever its points are: its verbs, the matrices from its points to those of the cubics' outline and to
    four a cubic, as a `VMobject` has them, and where in the latter a new piece begins. A piece with a line in it is closed by a line of
    its own."""
    verbs = np.frombuffer(verbs, np.uint8)
    takes = {_V.MoveTo: 1, _V.LineTo: 1, _V.CubicTo: 3}
    index = np.identity(int(sum(takes.get(v, 0) for v in verbs)))
    out, outline, own, breaks, at = [], [], [], [], 0
    straight = lambda a, b: [a, (2 * a + b) / 3, (a + 2 * b) / 3, b]  # noqa: E731
    for i, v in enumerate(verbs):
        if v == _V.MoveTo:
            here = start = index[at]
            if own:
                breaks.append(len(own))
            lines = False
            outline.append(here)
        elif v == _V.Close and not lines:
            out.append(v)
            continue
        else:
            piece = [here, *index[at:at + 3]] if v == _V.CubicTo else straight(here, start if v == _V.Close else index[at])
            here, lines = piece[-1], lines or v == _V.LineTo
            own += piece
            outline += piece[1:]
        out += [v] if v in (_V.MoveTo, _V.CubicTo) else [_V.CubicTo] if v == _V.LineTo else [_V.CubicTo, _V.Close]
        at += takes.get(v, 0)
    return np.array(out, np.uint8), np.array(outline), np.array(own), tuple(breaks)


def _ring(points: np.ndarray) -> np.ndarray:
    """The places round all of these."""
    from scipy.spatial import ConvexHull

    return points[ConvexHull(points).vertices]


# -- where the features lie, as an author says it ---------------------------------------------------


def _form(art, places, round, view, nose, neck) -> Form:
    eyes, sides = np.concatenate([np.zeros((0, 2)), *places["eyes"].values()]), list(places["eyes"])
    if round is None:
        if not art:
            raise ValueError("round: say the head's form, ((x, y), width, height), or give its drawings, whose box it then is")
        boxes = np.array([[m.get_corner(c)[:2] for c in ((-1, -1, 0), (1, 1, 0))] for m in art])
        low, high = boxes[:, 0].min(0), boxes[:, 1].max(0)
        centre, width, height = (low + high) / 2, *(high - low)
    else:
        try:
            centre, width, height = round
        except (TypeError, ValueError):
            raise ValueError(f"round: a head's form is ((x, y), width, height), not {round!r}") from None
    centre = np.array([float(v) for v in tuple(centre)[:2]])
    radii = (width / 2, height / 2, .85 * width / 2)
    if view is None and len(sides) != 2:
        if not sides:
            raise ValueError("view: nothing of the face is seen, so say from where the head is drawn, 3.14 from behind")
        view = (math.pi / 2 if sides[0] == "right" else -math.pi / 2, 0.0)
    elif view is None:  # the middle between the eyes is on the middle line of the head
        x = float(np.mean([places["eyes"][s].mean(0)[0] for s in places["eyes"]])) - centre[0]
        y = float(eyes[:, 1].mean()) - centre[1]
        deep = float(Form((0, 0), radii)._depth(np.array([[0.0, y]]))[0][0])
        view = (math.asin(min(max(x / max(deep, 1e-9), -.9), .9)), 0.0)
    elif isinstance(view, (int, float)):
        view = (float(view), 0.0)
    raised = ()
    if nose is not None:
        raised = [_nose(np.array(tuple(nose)[:2], float), Form(centre, radii, view=view))] if np.ndim(nose[0]) == 0 else [nose]
    return Form(centre, radii, view=view, raised=raised, neck=(centre[0], centre[1] - .74 * radii[1]) if neck is None else neck,
                side=len(sides) != 2 or abs(math.sin(view[0])) > math.sin(ASLANT))


def _nose(at: np.ndarray, form: Form) -> tuple:
    """How far a nose stands out: so far that it lies on the middle line of the face, wherever from that is seen, but some at least."""
    r, high = form.radii[0], NOSE
    if abs(math.sin(form.view[0])) > .2 and math.cos(form.view[0]) > .2:
        high = (float(at[0] - form.centre[0]) / math.tan(form.view[0]) - float(form._depth(at[None] - form.centre)[0][0])) / r
    high = min(max(high, NOSE), 2 * NOSE)
    return tuple(at), high * r, max(.115, .5 * high) * r


def _eye(given, side: str) -> np.ndarray:
    """The eight places round an eye: as given, of a middle and a size, or of a drawing of one."""
    rest = np.array([*EYES["rest"]["upper"], *EYES["rest"]["lower"]], float)
    way = 1.0 if side == "right" else -1.0  # its outer corner is on the picture's left
    if isinstance(given, Mobject):
        ends, upper, lower = _edges(given)
        at = lambda edge, xs: np.stack([np.interp(xs, edge[:, 0], edge[:, k]) for k in (0, 1)], 1)  # noqa: E731
        low, high = ends[0][0], ends[1][0]
        x = low + (rest[:, 0] * way + 1) / 2 * (high - low)
        out = np.concatenate([at(upper, x[:5]), at(lower, x[5:])])
        out[0], out[4] = (ends[0], ends[1]) if way > 0 else (ends[1], ends[0])
        return out
    if len(given) == 2 and np.shape(given[0]) in ((2,), (3,)):
        (x, y, *_), (w, h) = given
        return rest * (way * w / 2, h / 2) + (x, y)
    return np.array([tuple(p)[:2] for p in given], float)


def _brow(given, side: str) -> np.ndarray:
    if not isinstance(given, Mobject):
        return np.array([tuple(p)[:2] for p in given], float)
    share = np.array(BROWS["rest"]["line"], float)[:, 0]
    share = (share - share[0]) / (share[-1] - share[0])
    ends, upper, lower = _edges(given)
    if side == "left":
        share = 1 - share
    x = ends[0][0] + share * (ends[1][0] - ends[0][0])
    y = (np.interp(x, upper[:, 0], upper[:, 1]) + np.interp(x, lower[:, 0], lower[:, 1])) / 2
    out = np.stack([x, y], 1)
    out[0], out[-1] = (ends[0], ends[1]) if side == "right" else (ends[1], ends[0])
    return out


def _mouth(given) -> np.ndarray:
    if not isinstance(given, Mobject):
        return np.array([tuple(p)[:2] for p in given], float)
    ends, upper, lower = _edges(given)
    x = np.linspace(ends[0][0], ends[1][0], 7)
    y = (np.interp(x, upper[:, 0], upper[:, 1]) + np.interp(x, lower[:, 0], lower[:, 1])) / 2
    y[0], y[-1] = ends[0][1], ends[1][1]
    return np.stack([x, y], 1)


def _scene_points(m: Mobject) -> list[np.ndarray]:
    """Points along each path of a drawing, where they are seen."""
    out = []
    t = np.linspace(0, 1, 9)[:, None]
    for h in outlines(m):
        verbs, pts = outline_of(h)
        M, at = map_of(h, None)
        for c, _ in cubics(verbs, pts @ M.T + at):
            a, b, d, e = (c[:, k][:, None] for k in range(4))
            out.append((((1 - t) ** 3) * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * d + t ** 3 * e).reshape(-1, 2))
    if not out:
        raise ValueError(f"{m!r} has no outline to take a feature's places from")
    return out


def _edges(m: Mobject) -> tuple:
    """The left and the right end of what is drawn, and its upper and lower edge from the one to the other."""
    p = max(_scene_points(m), key=lambda q: float(np.prod(np.ptp(q, axis=0) + 1e-9)))
    a, b = p[p[:, 0].argmin()], p[p[:, 0].argmax()]
    x = np.linspace(a[0], b[0], 65)
    w = x[1] - x[0]
    upper, lower = [], []
    for v in x:
        near = p[abs(p[:, 0] - v) <= w]
        near = near if len(near) else p[abs(p[:, 0] - v).argsort()[:2]]
        upper.append(near[:, 1].max()), lower.append(near[:, 1].min())
    upper[0] = lower[0] = a[1]
    upper[-1] = lower[-1] = b[1]
    return (a, b), np.c_[x, upper], np.c_[x, lower]


def _drawn(m: Mobject) -> tuple[Drawn, ...]:
    """A feature's own drawing, each path where it is seen and as it is painted."""
    out = []
    for h in outlines(m):
        verbs, pts = outline_of(h)
        M, at = map_of(h, None)
        pieces = cubics(verbs, pts @ M.T + at)
        verbs = np.concatenate([np.r_[_V.MoveTo, np.full(len(c), _V.CubicTo), [_V.Close] * shut] for c, shut in pieces]).astype(np.uint8)
        points = np.concatenate([np.r_[c[:1, 0], c[:, 1:].reshape(-1, 2)] for c, _ in pieces])
        out.append(Drawn(verbs, points, _painted(h, "fill_color"), *_painted(h, "fill_opacity"), _line(h)))
    return tuple(out)


def _line(h: Mobject) -> Line | None:
    """The line along a path, None where it has none."""
    (wide,), (drawn,) = (_painted(h, name) for name in ("stroke_width", "stroke_opacity"))
    wide = fold(wide * float(line_scale(owner_of(h))))
    return Line(_painted(h, "stroke_color"), wide, drawn, h.node.cap, h.node.join) if _some(wide) and _some(drawn) else None


def _painted(h: Mobject, name: str) -> tuple:
    """How a path is painted: numbers, or the values that they follow."""
    v = h.node.base(name)
    return tuple(x if isinstance(x, X.Expr) else float(x) for x in map(fold, v if isinstance(v, tuple) else (v,)))


def _some(v) -> bool:
    """Whether there is any of it, now or, where it follows a value, at some time."""
    return isinstance(v, X.Expr) or v > 0


def _ink(ink, eyes) -> Ink:
    from palladion.mobject.effects import _one_color
    from palladion.paint.gradients import Paint

    out = ink if isinstance(ink, Ink) else Ink()
    said = dict(ink) if isinstance(ink, Mapping) else {}
    if odd := set(said) - set(Ink.__dataclass_fields__):
        raise TypeError(f"ink: a face has {', '.join(Ink.__dataclass_fields__)}, not {sorted(odd)[0]!r}")
    drawn = next((e for e in eyes.values() if isinstance(e, Mobject)), None)
    if drawn is not None:  # as the eye is painted that it takes the place of
        paths = sorted(outlines(drawn), key=lambda h: -h.width * h.height)
        filled = [_some(_painted(h, "fill_opacity")[0]) for h in paths]
        if len(paths) > 1:
            said = {"iris": _painted(paths[1], "fill_color" if filled[1] else "stroke_color")} | said
            if filled[0]:
                said = {"white": _painted(paths[0], "fill_color")} | said
    return replace(out, **{k: v if isinstance(v, (int, float, Paint)) or v is None else tuple(_one_color("ink", v))[:3] for k, v in said.items()})


def _taken_out(m, but: Mobject | None = None) -> None:
    """Takes a part out of the picture it is in."""
    if not isinstance(m, Mobject):
        return
    top = owner_of(m) if m.node is not None else None
    if top is None or top is but:
        return
    if (holder := next((h for h in top.get_family() if any(q is m for q in h._submobjects)), None)) is not None:
        holder.remove(m)


__all__ = ["Face"]
