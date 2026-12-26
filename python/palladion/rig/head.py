"""`P.Face`: a head that turns, and a face that acts and looks at things.

**What is drawn of the head lies on a rounded form** (`form.Form`) and is bent by the head's turn as a drawing on a ball would be,
its curves cut once for it (`bend`). **The features** are `face.Features`: eyes, brows and a mouth, each one drawing that goes into any of
its shapes. Every outline is a constant matrix times a few values, and the values are expressions of the face's controls: how far it has
turned, where it looks, how much there is of each shape.

**The eyes go to a thing at once and the head comes after** (`gaze`). What is looked at is a point, and where the irises stand is what the
head's own turn leaves of the way there. So eyes that stay on something turn back in a head that goes on turning, with nothing said of it.

**What a face does is decided once and laid out by each drawing.** `Acting` is what is told: from all that is said and looked at it
finds how the head is turned, where the eyes stand and the lids (`_decide`). A `Face` lays that out on its drawing (`_lay`), and
`turnaround.Head`, which has several of them, hands it to each."""

from __future__ import annotations

import functools
import math
import zlib
from dataclasses import replace
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject
from palladion.mobject.layer import Layer, line_scale
from palladion.mobject.membership import owner_of
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.mobject.vmobject import VMobject
from palladion.timeline.stepped import Stepped

from .bend import TOLERANCE, Bendable, bendables, cubics
from .edge import Edge
from .ending import ENDS, Ending, ended, ending
from .expressions import EXPRESSIONS
from .face import BROWS, EYES, LOWER, OPENING, OPENS, Drawn, Features, Ink, Line, Piece, Run
from .form import Alike, Form, Turn, _none, leaning
from .gaze import ABOUT, FOLLOWS, GAZE, LIDS, STEADY, is_share
from .lining import lining
from .meets import in_order, rows
from .neck import ALONG, BENDS, LATE, Stand, UnderJaw
from .parts import Bent, bend, bent_by, map_of, outline_of, outlines
from .places import Follow
from .points import Place
from .pose import Controls, follows
from .posed import Posed
from .reads import Pair, both, by_itself, now, place_of, write
from .sees import Sees
from .sheet import Laid, Sheet
from .skeleton import SIDES, Placed
from .skin import Added, Jaw, Later, Pull, Swung, Together
from .spring import Spring, following
from .tone import alike, largest, painted_at, paints, shades, tone

_V = fb.PathVerb
#: What a face is called in its own poses, and the numbers these have besides the shapes of its features: how far the head has turned, to
#: positive x, up and counterclockwise; how far the lids are down; where the eyes look, from -1 to 1 of what they can.
ALONE, NUMBERS = "face", {"turn": 0.0, "nod": 0.0, "tilt": 0.0, "blink": 0.0, "look x": 0.0, "look y": 0.0}
#: How far behind the head, in radians, what hangs on it comes at the most.
LAGS = .45
#: How fast an eye on the far side gets narrower on the way to a view from the side, half of which has none of it.
NARROWS = 2.4
#: From where on a lock that goes back to its root is gone, `near` being .5 where the two views change.
GONE = .4
#: How far an eye turns, aside and up, when `look` is 1.
ASIDE, UP = .62, .48
#: A head drawn from farther aside than this, in radians, has its features told as they are drawn: the middle of the face is nearly its edge.
ASLANT = .95
#: How far aside of the chin the jaw goes along as the mouth opens, in halves of the head's width.
JAWS = .75
#: Where the jaw hangs of a head seen from the side: behind the middle of its form, in halves of the width, and over the mouth, in halves of the height.
HINGE = .12, .40
#: How far a nose stands out, in halves of the head's width.
NOSE = .15
#: How thick its jaw is over a neck of the same drawing, in the same, and how high that stands out of the light's form, in its own thickness:
#: less than all of it, so that light from the front leaves the chin itself alone.
JAW, JAW_UP = .3, .8
#: Light looks at a drawing as flat, and by a near lamp each view of a head would be lit from elsewhere. So the lamp shines on a place as deep in front of the
#: head's middle as its face lies on the whole, a share of the form's depth, and from this much farther off, by a reach as much larger (`light._turn_lamps`).
DEEP, FARTHER = .6, 2.0
#: And how high its chin lies over its neck, for the shadow that it throws there, in the same.
CHIN = .45
#: The line of the skin along open lips, as a piece of the mouth.
CUT = "along the lips"
#: The first of the values by which the skin on the head itself goes that are those of an open mouth (`Face._opening`), after the form's own.
OPENED = 5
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


class Acting(Sees):
    """A face that is told what to do, of one drawing (`Face`) or of several (`turnaround.Head`)."""

    #: A point of the figure it is on.
    _among = None

    #: Whence its `turn` and `nod` are counted, how far each way a gaze by itself takes the head, how far before the picture what it looks at is, and
    #: how much farther round than the head goes what hangs from it.
    _from, _round_by, _far, _farther = (0.0, 0.0), ((-.55, .55), (-.4, .4)), 1.0, 1.25

    #: How it stands on its neck, how far each frame the body comes after its turn, and a body drawn by itself: its way of bending, the values and the paths.
    _stand, _turning, _body = None, None, None

    #: The neck among what it stands on, as somebody last asked (`_find_neck`), and what it then was found by.
    _neck = None

    def _acts(self, features: Features, expressions: Mapping, centre, radii, eyes, alive: float, **rest) -> None:
        """Before the layer is made. `centre`, `radii`: its head's form; `eyes`: the place between its eyes, from which it looks; `rest`: numbers
        of its poses that are other than 0 as it was drawn."""
        self.expressions, self.alive = {**EXPRESSIONS, **expressions}, float(alive)
        self._begin(Controls(None, features.drawings, pairs=features.pairs, whole={ALONE: self.expressions}, alone=ALONE, numbers={ALONE: NUMBERS | rest}, sees=ALONE))
        self._centre, self._radii, self._looks_out = (tuple(map(float, v)) for v in (centre, radii, eyes))
        self._stands: tuple | None = None  # what the collar is on, in a figure: that joint, and the one that carries the head
        self._blinks = None if not alive else self._blinking(self.alive)

    # -- what is said of it ----------------------------------------------------------------
    def set(self, expression: str | Mapping | None = None, **said):
        """Changes what the face does and leaves the rest: `set("happy")`, `set({"happy": .5, "surprised": .3})`, `set(turn=.3, nod=-.1)`
        (radians), `set(look=(.5, .1))`, `set(blink=1)`, `set(mouth="oh", eyes={"wide": .5})`. Before the first play a number may be a value to follow."""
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

    def _may_have(self, control) -> None:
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
        (yaw0, pitch0), goes, eyes = self._from, [0.0, 0.0], [0.0, 0.0]
        ways = {thing: self._way_to(thing, yaw0 + turn) for thing in dict.fromkeys(c[1][1] for c in shares)}
        for (_, (what, thing)), much in shares.items():
            if what == "head":
                goes = [v + much * (w - base) for v, w, base in zip(goes, ways[thing], (yaw0 + turn, pitch0 + nod))]
        if any(what == "head" for _, (what, _) in shares):
            turn, nod = (_faces(v, more, *most) for v, more, most in zip((turn, nod), goes, self._round_by))
        for (_, (what, thing)), much in shares.items():
            if what == "eyes":
                eyes = [v + much * (w - base) for v, w, base in zip(eyes, ways[thing], (yaw0 + turn, pitch0 + nod))]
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

    def _decide(self) -> Does:
        """What it does, by all that is said of it and what it looks at."""
        says, read = self._numbers_said(), lambda t: t.node.read("value", 0)
        turn, nod, look = says["turn"], says["nod"], (says["look x"], says["look y"])
        if shares := {c: read(t) for c, t in self._said.items() if is_share(c)}:
            (turn, nod), eyes = self._toward(turn, nod, shares)
            look = tuple(v + X.tanh(X.lift(w) / far) for v, w, far in zip(look, eyes, (ASIDE, UP)))
        lids = [says["blink"], *(read(t) for t in (self._said.get(LIDS), self._blinks) if t is not None)]
        return Does(Turn(turn, nod, says["tilt"]), look, functools.reduce(X.maximum, lids))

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
                v = more * v + LAGS * X.tanh((after(late[name].node, more * v) - more * v) / LAGS)  # its roots hold it, however fast the head spins
            out.append(v)
        return Turn(out[0], out[1], out[2] + roll, turn.x + dx * k, turn.y + dy * k)

    def _blinking(self, much: float) -> ValueTracker:
        """The lids by themselves: down for a sixth of a second every few seconds, never evenly, another way for every face."""
        rng = np.random.default_rng(zlib.crc32(np.round([*self._centre, *self._radii, *self._eyes_at], 6).tobytes()))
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
        return control != STEADY if name == GAZE else what[0] == "number" or name in self._controls.drawings and what[1] != self._controls.drawings[name][0]

    def _whole_pose(self, says: dict) -> dict:
        for n, shapes in self._controls.drawings.items():
            if all((n, ("drawing", d)) in says for d in shapes[1:]):
                says[n, ("drawing", shapes[0])] = 1.0 - sum(says[n, ("drawing", d)] for d in shapes[1:])
        return says

    # -- on its neck -----------------------------------------------------------------------
    @property
    def _collar(self) -> np.ndarray | None:
        return None if self._stand is None else self._stand.collar

    def _standing(self, turn: Turn, yaw, pitch) -> tuple[Turn, tuple]:
        """The head's turn with the way its neck carries it, and how the neck and the body are turned (`Does.stands`). `yaw`, `pitch`: how it is
        turned in all."""
        stand = self._stand
        if stand is None:
            return turn, (0.0, 0.0)
        round_ = self._body_turned(yaw) if stand.wide and stand.follows else 0.0
        if self._stands is None and stand.wide and stand.follows:
            round_ = fold(round_ - stand.drawn)
        x, y, upper = stand.carried(yaw, pitch, turn.roll, round_, None if self._stands is None else self._collar_now(X))
        return turn._replace(x=x, y=y), (upper, round_)

    def _body_turned(self, yaw):
        """How far round the body is, some time after the head; 0 on a figure, whose it is."""
        round_ = 0.0 if self._stands is not None else fold(self._stand.turned(yaw))
        if isinstance(round_, X.Expr):
            self._turning = self._turning or self._own(ValueTracker(0.0))
            write(self._turning.node, "value", (round_, 0.0))
            round_ = LATE.after(self._turning.node, round_)
        return round_

    def _put_body(self, body: Mobject, under: Sequence[tuple]) -> None:
        """Lays the body on each of the layers `under`, given with the map from its coordinates to those of the head: one drawing, bent as one."""
        self._assert_valid_submobjects([body])
        if odd := next((h for h in body.get_family() if isinstance(h, Posed)), None):
            raise ValueError(f"body: {odd!r} moves by itself, so the head is put on it, `rig.add(head, on=\"head\")`, and has no other body")
        _taken_out(body)
        for h in outlines(body):  # once, and the copies have it from that
            outline_of(h)
        copies = [body, *(body.copy() for _ in under[1:])]
        way = pairs = shapes = None
        self._body = None, None, []
        for b, (layer, M, t) in zip(copies, under):
            layer.add(b)
            paths = [(h, *outline_of(h), *map_of(h, owner_of(layer))) for h in outlines(b)]
            paths = [(h, verbs, pts, M @ A, M @ a + t) for h, verbs, pts, A, a in paths]
            if way is None:
                drawn = [(verbs, pts @ A.T + a) for _, verbs, pts, A, a in paths]
                self._stand.on(np.concatenate([p for _, p in drawn]))
                way = self._stand.body()
                pairs = [self._own(Pair()) for _ in range(len(way))]
                shapes = bendables(drawn, way, moves=[way.moved(*p) for p in self._body_poses()], tolerance=min(TOLERANCE, max(self._radii) / 10800))
                columns = [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs]
            for (h, _, _, A, a), shape in zip(paths, shapes):
                bend(h, Bent(self, ("body", None), A, a), shape, shape.weights, columns)
            self._body = way, pairs, [*self._body[2], *(h for h, *_ in paths)]
        self._unsettled = True

    def _body_poses(self) -> list[tuple]:
        return [self._stand.poses(*p)[1:] for p in POSES]

    def _turn_body(self, turn: Turn, stands: tuple) -> None:
        if self._body is not None:
            way, pairs, _ = self._body
            for t, m in zip(pairs, way.moves(self._upper(turn, stands), stands[1])):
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
        return "body", "body"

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

    def _faces(self) -> Sequence["Face"]:
        """The drawings of its head."""
        return self,

    def _sheet(self, name) -> Sheet:
        way, pairs, _ = self._body
        return Sheet(way, [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs], [way.moved(*p) for p in self._body_poses()], way.over)

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        self._settle()
        way, pairs, _ = self._body
        return points + way.weights(points) @ now([v for t in pairs for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)

    def _collar_now(self, m) -> Placed:
        """Where the collar stands and how it is turned, in the face's coordinates."""
        x, y = map(float, self._collar)
        if self._stands is None or m is np:
            return Placed(x, y, 0.0)
        body, head, M, t = self._stands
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
        self._stands = body, head, *place_of(self)
        self._unsettled = True

    def _settle(self) -> None:
        """The collar goes with the figure, and so does a hand it looks at, so what was said of that comes first."""
        among = self._itself.__dict__.get("_among")
        if among is not None and (figure := among.rig) is not None:
            figure._settle()
        super()._settle()

    def _calls(self, name: str) -> str:
        """What a figure's poses call `name` of it, in its own."""
        return name if name in self._controls.drawings or name == GAZE else ALONE


class Face(Acting):
    """A head that turns and a face that acts: `face = P.Face(skull, ears, eyes=..., brows=..., mouth=...)`, then
    `face.animate.set("happy")`, `face.animate.set(turn=.3, mouth={"oh": .6})`, `face.animate.look_at(bird)`.

    The drawings are of the head without its features, from the back to the front. `eyes` and `brows` say for the "left" side and the
    "right" (the character's own, its right one on the left of the picture) where the features lie at rest: an eye by its middle and its width
    and height, `((x, y), (w, h))`, or by eight places, five over the upper lid from the outer corner to the inner one and three along the lower;
    a brow by five places from its outer end; `mouth` by three places or more from the picture's left to its right. Each may be a part of a
    drawing instead. A brow is then that drawing, a shape or a line, bent; an eye and a mouth take its places and give way to ones that open
    and close.

    `round`: the form the head has, `((x, y), width, height)`; its drawings' box unless given. `view`: how far it is turned in the drawing, one
    angle to positive x or (aside, up); from where its eyes are unless given. `nose` stands out of the form, `neck` is the place it turns about,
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
        places = {"eyes": {s: _eye(eyes[s], s) for s in eyes}, "brows": {s: _brow(brows[s], s) for s in brows}, "mouth": None if mouth is None else _mouth(mouth)}
        self.form = _form(art, places, round, view, nose, neck)
        own = {f"{s} brow": _drawn(brows[s]) for s in brows if isinstance(brows[s], Mobject)}
        self.features = Features(self.form, **places, ink=ink, shapes=shapes, own=own)
        rx, ry, _ = self.form.radii
        self._mouth_at = None if mouth is None else self._mouth_from(self.form.front(places["mouth"]), eyes)
        self._chin = np.array(tuple(chin)[:2], float) if chin is not None else self.form.seen([(0.0 if mouth is None else self._mouth_at[0], -.88 * ry)])[0]
        self._lips = None if self.features.opens is None else np.array(places["mouth"])[:: 1 if "right" in eyes else -1]  # from the corner of the mouth to its front
        self._lowest = self._chin if chin is not None else self.form.seen([(0.0 if self._mouth_at is None else self._mouth_at[0], -.97 * ry)])[0]
        self._edge: Edge | None = None  # of what is drawn on the head itself
        self._linings: list = []  # what is seen of the inside of its hair, each with how much it is there
        self._stand = None if collar is None and body is None else Stand(self.form.neck, collar, half=rx, view=self.form.view, follows=follows, bends=bends)
        self._ways: dict = {}  # how a drawing is bent: the way, its values, and what comes after in it
        self._bending: list = []
        self._art: dict[tuple, list] = {}  # the paths bent in each way: their outlines, and the maps to its coordinates
        # As one view of a head: those beside it, by which it goes toward them, and what each feature was last bent by.
        self._next_views, self._by_side, self._bent_as, self._endings = (), {}, {}, {}
        self._turned = Turn()  # how it stands against how it was drawn
        self._swings: tuple | None = None  # by which the skin goes with the lips (`_swing`)
        self._cut = None  # the line of the skin where open lips cut it (`_line_cut`)
        self._comes: dict[tuple, tuple] = {}  # where each feature comes to in all that it does
        self._pairs: dict = {}
        self._live: dict = {}  # the values of each feature that anything moves, as its outlines are made for them
        self._pieces: dict[str, list] = {}  # by whose values they take: the path, its matrices, its points at rest
        self._eyes_at = np.mean([self.form.front(p).mean(0) for p in places["eyes"].values()] or [(0.0, .1 * ry)], axis=0)
        self._head = None  # the `turnaround.Head` that this is one view of
        self._from, self._far = self.form.view, BEFORE * 2 * float(rx)
        self._acts(self.features, expressions or {}, self.form.centre, self.form.radii, self.form.seen([self._eyes_at])[0], alive)
        super().__init__(key=key, **layer)
        for what in ("eyes", "brows"):
            for m in given.values() if isinstance(given := self._given[what], Mapping) else ():
                _taken_out(m)
        _taken_out(mouth)
        self._given = None
        self._behind, self._under, self._skin, self._drawn_on, self._front = (_plain() for _ in range(5))
        super().add(self._behind, self._under, self._skin, self._drawn_on, self._front)
        self._middle = {n: np.r_[p, 0] for n, p in self._middles(places).items()}  # in the head's space, and how much deeper as it comes round to us (`Form.at`)
        self._known = self._middle | {n: np.r_[p, 0] for n, p in self._others(places).items()}
        self._sits: dict[str, np.ndarray] = {}  # how far each feature is from the form, for it lies on the head as it is drawn (`_edges`)
        for n in self._middle:
            self._places[n] = Spot(self, n, self._rest(n))
        self._bind()
        self._draw_features()
        if body is not None:
            self._put_body(body, [(self._under, np.eye(2), np.zeros(2))])
        self._on_skin = self._way(1.0, None, None)  # how a drawing on the head itself is bent, there or not: light on the features goes by it
        if art:
            self.add(*art)
        self._members_changed()
        self._settle()

    def __repr__(self) -> str:
        return f"<Face, {len(self.expressions)} expressions>"

    def _hand_over(self) -> None:
        super()._hand_over()
        for inside, shown in self._linings:  # its hair may have been painted with something else since
            inside.tie(self._front, shown)

    def _copied(self) -> None:
        super()._copied()
        self._swings = None
        if not SHADOW[0]:
            self._head = None  # a head that is copied with its views says so after
            for h in self._bending:
                bent_by(h, h._bent.to(self))

    def _copied_late(self, new: "Face", memo: dict) -> None:
        head = new._head
        super()._copied_late(new, memo)
        new._head = head  # which has told it so already

    # -- what it is made of --------------------------------------------------------------
    def add(self, *mobjects, over: float = 1.0, behind: bool = False, loose: Spring | None = None, tips: Sequence | None = None,
            lined: bool | None = None) -> "Face":
        """Lays more drawings on the head: `face.add(hair, over=1.3, loose=P.Spring(2.4, .3))`. `over`: how far out they lie, 1 on the face
        itself, under the features; more is before them, hair at 1.2 to 1.35, a hat, glasses at 1.05, and goes round farther as the head
        turns. `behind`: they are drawn behind the head and lie on its far side, which goes the other way. `loose`: what stands out from the head comes after it on a spring, its tips most;
        `tips` says how much by place, `[((x, y), 1), ((x, y), 0), ...]`.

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
        lined = loose is not None and over > 1 and not behind if lined is None else lined
        M, t = place_of(self)
        inside = lining(parts, [self._skin], float(self.form.radii[0]) * math.sqrt(abs(np.linalg.det(M))), lambda p: self._is_head((p - t) @ np.linalg.inv(M).T)) if lined else None
        for m in parts:
            _taken_out(m, but=self)
        if self._stand is not None and self._body is None and over == 1 and loose is None:
            self._stands_wider(parts)
        (self._behind if behind else self._skin if over == 1 and loose is None else self._front).add(*parts)
        if over == 1 and loose is None and not behind:
            self._edges(parts)
        self._bend_art(parts, how := self._way(float(over), loose, tips, behind))
        if how == self._on_skin and self.features.opens is not None:
            self._line_cut(OPENS)
        if inside is not None and inside.shapes:
            self._behind.add_to_back(*inside.shapes)
            self._bend_art(inside.shapes, how)
            self._linings.append((inside, self._own(ValueTracker(1.0))))
            inside.tie(self._front, self._linings[-1][1])
        return self

    def remove(self, *mobjects) -> "Face":
        """Takes off what was laid on it, and what one sees of the inside of that."""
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

    def _is_body(self, points: np.ndarray) -> bool:
        """Whether a drawing is of a neck and shoulders alone."""
        return points[:, 1].max() < self.form.centre[1] - .25 * self.form.radii[1] and points[:, 1].min() < self._stand.collar[1]

    def _stands_wider(self, parts: Sequence[Mobject]) -> None:
        """Shoulders that join turn as far as they go, and so does what lies on them already."""
        drawn = [pts @ M.T + t for m in parts for h in outlines(m) for (_, pts), (M, t) in ((outline_of(h), map_of(h, self)),)]
        if not drawn or not self._stand.on(np.concatenate(drawn)):
            return
        for how, (way, pairs, late) in self._ways.items():
            if isinstance(way, UnderJaw) or how[2] == "body":
                self._ways[how] = way, pairs, late = self._stand.below() if how[2] == "body" else self._stand.under(way.first, self._lowest), pairs, late
                again, self._art[how] = self._art.get(how, []), []
                for h, shape, M, t in again:
                    self._bends(h, how, replace(shape, weights=way.weights(shape.points)), M, t)

    def _edges(self, parts: Sequence[Mobject]) -> None:
        """The form of what is drawn on the head itself has its edge where that has (`Form.edged`), and what is on it already goes by it."""
        how, them = self._on_skin, []
        for m in parts:
            paths = [(h, *outline_of(h), *map_of(h, self)) for h in outlines(m)]
            paths = [(h, _Outline(verbs, pts @ M.T + t), M, t) for h, verbs, pts, M, t in paths]
            if paths and not (self._stand is not None and self._is_body(np.concatenate([p.points for _, p, *_ in paths]))):
                them += paths
        if not them:
            return
        way, pairs, late = self._ways[how]
        again, self._art[how] = self._art.get(how, []), []
        self._edge = Edge([*again, *them], self.form)
        bends = Added(self.form.edged(self._edge.deep), (way.first if isinstance(way, UnderJaw) else way).second)
        self._ways[how] = way, *_ = self._stand.under(bends, self._lowest) if isinstance(way, UnderJaw) else bends, pairs, late
        self._sit(bends.first)
        for h, shape, M, t in again:
            self._bends(h, how, replace(shape, weights=rows(shape.verbs, shape.points, way)), M, t)

    def _sit(self, drawn: Form) -> None:
        """Has each feature, and each place that is known, go as the skin does that it lies on: near the edge it has little depth. An eye and its brow have
        more, as on a round head, or a far eye went no nearer to the edge as the head turns away."""
        rounder = self.form.edged(lambda q: np.stack([s := np.clip(drawn.edge(q)[:, 0], 0, 1) ** .5, drawn.edge(q)[:, 1] / (1 + s)], 1))
        rest = {n: self.form.at([p])[0] for n, p in self._known.items() if n in self._shows or not n.endswith("eye")}
        rest |= {n: rest["mouth"] for n in rest if n.endswith("corner")} | {n.replace("eye", "brow"): p for n, p in rest.items() if n.endswith("eye")}
        for n, at in rest.items():
            was, self._sits[n] = self._sits.get(n, 0.0), (rounder if n.endswith(("eye", "brow")) else drawn).lower(at)
            for them in (self._middle, self._known):
                if n in them:
                    them[n] = them[n] + self._sits[n] - was

    def _bend_art(self, parts: Sequence[Mobject], how: tuple) -> None:
        """Has drawings that are laid on it already bend in the way `how`."""
        for m in parts:
            paths = [(h, *outline_of(h), *map_of(h, self)) for h in outlines(m)]
            paths = [(h, verbs, pts @ M.T + t, M, t) for h, verbs, pts, M, t in paths]
            # All of a drawing goes one way, or what lies side by side in it would come apart.
            body = isinstance(self._ways[how][0], UnderJaw) and paths and self._is_body(np.concatenate([p for _, _, p, *_ in paths]))
            self._bend_paths(paths, self._way(how[0], None, None, how[1], body=True) if body else how)

    def _bend_paths(self, paths: Sequence[tuple], how: tuple) -> None:
        way, size = self._ways[how][0], float(max(self.form.radii))
        shapes = bendables([(verbs, pts) for _, verbs, pts, *_ in paths], way, moves=[way.moved(*p) for p in self._poses(how)],
                           tolerance=min(TOLERANCE, size / 10800))
        for (h, _, _, M, t), shape in zip(paths, shapes):
            self._bends(h, how, shape, M, t)
            self._bending.append(h)
        self._unsettled = True

    def _bends(self, h: Mobject, how: tuple, shape: Bendable, M: np.ndarray, t: np.ndarray) -> None:
        """Has a path bend by the values of the way `how`."""
        bend(h, Bent(self, ("art", how), M, t), shape, shape.weights, [(v.node.read("value", 0), v.node.read("value", 1)) for v in self._ways[how][1]])
        self._art.setdefault(how, []).append((h, shape, M, t))

    # -- as one view of a head, on the way to those beside it -----------------------------
    def _goes_toward(self, beside: Sequence["Beside"], made: dict) -> None:
        """Has what is laid on it go toward the views beside it. `made` keeps the outlines there are: its mirror picture goes the same ways."""
        self._next_views = tuple(beside)
        for k, b in enumerate(self._next_views):
            if self._on_skin in b.toward:
                b.toward[self._on_skin][0].opened = slice(OPENED, OPENED + len(b.view._opening())), self._opens_by(k)[1]
        for how, them in self._art.items():
            towards = [b.toward[how][0] for b in self._next_views if how in b.toward]
            if towards:
                values = [(v.node.read("value", 0), v.node.read("value", 1)) for v in self._bending_by(how)[1]]
                head = max(range(len(them)), key=lambda i: float(np.prod(np.ptp(them[i][1].points, axis=0))))  # what lies under it goes behind it
                for i, (h, shape, M, t) in enumerate(them):
                    key = how, i, *map(id, towards)
                    if key not in made:
                        made[key] = np.concatenate([shape.weights, *(w.rows(shape.verbs, shape.points, i < head, i) for w in towards)], axis=1), []
                    columns, outline = made[key]
                    bend(h, Bent(self, ("art", how), M, t), shape, columns, values)
                    if outline:  # one net lies under both
                        h.node.terms = tuple((m, v) for m, (_, v) in zip(outline, h.node.terms))
                    outline[:] = [m for m, _ in h.node.terms]
                    for k in (k for k, b in enumerate(self._next_views) if how in b.toward and i in b.toward[how][0].goes):
                        much = self._part_of("much", k, 0).node.read("value", 0)
                        if h.visible is not False:  # its line would be a thorn at the last
                            h.visible = much < GONE if h.visible is True else h.visible & (much < GONE)
        if self.features.opens is None and "mouth" in self._pieces:
            self._ends_before([ending(self, k) for k, b in enumerate(self._next_views) if b.view.features.opens is not None])

    def _ends_before(self, openings: Sequence[Ending]) -> None:
        """Has the skin end before open lips on the way to a view from the side."""
        if not openings:
            return
        self._endings = {e.side: e for e in openings}
        verbs, rest = ended(self.form, openings)
        h, four = VMobject(fill_color="#000000", fill_opacity=1, stroke_width=0), _four(verbs)
        begins = 4 * np.cumsum(verbs == _V.CubicTo)[verbs == _V.MoveTo]
        self._skin.set_clip(h)
        h._set_points(np.c_[rest[four], np.zeros(len(four))], breaks=tuple(map(int, begins[1:])))  # in the coordinates of what it is in, turned or not
        self._pieces["mouth"].append((h, verbs, None, rest, ENDS))
        self._bending.append(h)
        self._line_cut(ENDS)

    def _line_cut(self, name: str) -> None:
        """The line round the skin goes on where the open lips cut it: `name`, the piece of the mouth it is seen in."""
        if any(h is self._cut for h in self._skin):
            self._skin.remove(self._cut)
            self._pieces["mouth"] = [p for p in self._pieces["mouth"] if p[0] is not self._cut]
            self._bending = [h for h in self._bending if h is not self._cut]
        if not (skin := self._art.get(self._on_skin)):
            return
        line = _line(max(skin, key=lambda a: float(np.prod(np.ptp(a[1].points, axis=0))))[0])
        if line is None:
            return
        # Half of it is cut away, and what is left shows on the skin alone.
        self._cut = h = VMobject(fill_opacity=0, stroke_color=line.colour, stroke_width=2 * line.width / STROKE_WIDTH_UNIT, stroke_opacity=line.opacity)
        rest, on = self._piece_of("mouth", name)[3], self._along_lips(name)
        each = 2 if name == OPENS else 5
        verbs = np.array([_V.MoveTo, *[_V.CubicTo] * each] * (len(on) // (3 * each + 1)), np.uint8)
        four = _four(verbs)
        h._set_points(np.c_[rest[on][four], np.zeros(len(four))], breaks=tuple(range(4 * each, len(four), 4 * each)))
        h.node.blend, self._skin.node.isolate = fb.BlendMode.Atop, True
        self._skin.add(h)
        self._pieces["mouth"].append((h, verbs, None, rest[on], CUT))
        self._bending.append(h)
        self._bent_as.pop("mouth", None)
        self._unsettled = True

    def _along_lips(self, name: str) -> np.ndarray:
        """Which points of the outline that the skin is seen in the line goes along. From the side two cubics for each lip, from the edge of the face to the
        mouth: between them there is none, for one looks into the mouth. Before that view comes the cheek past the mouth has its edge."""
        if name == OPENS:
            return OPENING.start + np.r_[0:7, 9:16]
        n, whole = len(self._piece_of("mouth", name)[3]), [len(e.rest) for e in self._endings.values()]
        return np.concatenate([n - sum(whole[k:]) + np.arange(16) for k in range(len(whole))])

    def _part_of(self, *key) -> Pair:
        """A value of this view's or of one beside it by so much as it goes there (`_go`), worked out once for all that reads it: `("left", what, sides, c)` what
        is left of a value of its own that goes to those `sides`; `("to", side, whether the other's, what, c)`; `("much", side, x or y)`; `("flat", side, what,
        c)`, what of it is aside and goes as it gets narrower, None for a place itself, and `("shut", ...)` all of it as fast; and as `Ending` counts it,
        `("all", ...)` and `("ahead", ...)` like `"to"`, and `("steps", side, x or y)`."""
        if key not in self._by_side:
            self._by_side[key] = self._own(Pair())
        return self._by_side[key]

    def _raw(self, what, c: int) -> Pair:
        """The value of a way of bending or of a feature, whatever is beside it."""
        return self._ways[what][1][c] if what in self._ways else self._pairs[what, c]

    def _go(self, near: Sequence, lean=0.0) -> None:
        """`near`: how much of the way it goes to each of the views beside it; `lean`: how far its upright line is tilted."""
        for (kind, *key), v in self._by_side.items():
            if kind in ("much", "steps"):
                side, k = key
                much = near[side] if kind == "much" else self._endings[side].steps(near[side]) - sum(self._endings[side].far)
                value = (0.0, much) if k else (much, 0.0)
            elif kind == "left":
                what, sides, c = key
                opened = what == self._on_skin and OPENED <= c < OPENED + len(self._opening())
                left, raw = 1.0 - sum((near[k] if not opened or (by := self._opens_by(k)[0]) == 1 else by * near[k] for k in sides), 0.0), self._raw(what, c).node
                value = left * raw.read("value", 0), left * raw.read("value", 1)
            elif kind in ("flat", "shut"):
                side, what, c = key
                x, y = ((1.0 - c, float(c)) if what is None else (self._raw(what, c).node.read("value", k) for k in (0, 1)))
                if kind == "shut":
                    much = X.minimum(1.0, NARROWS * near[side])
                    write(v.node, "value", (fold(much * x), fold(much * y)))
                    continue
                u, v_ = (1.0, 0.0) if _none(lean) else (X.cos(lean), X.sin(lean))
                much = X.minimum(1.0, NARROWS * near[side])
                far, up = much * (u * x + v_ * y), X.smoothstep(much, over=(.6, 1.0)) * (u * y - v_ * x)  # and at last as low as narrow, not a hair
                value = far * u - up * v_, far * v_ + up * u
            else:
                side, others, what, c = key
                b, much = self._next_views[side], near[side] if kind == "to" else 1.0 if kind == "all" else self._endings[side].steps(near[side])
                x, y = ((b.view if others else self)._raw(what, c).node.read("value", k) for k in (0, 1))
                (p, q), (r, s) = b.M.tolist() if others else ((1.0, 0.0), (0.0, 1.0))
                value = much * (p * x + q * y), much * (r * x + s * y)
            write(v.node, "value", tuple(map(fold, value)))

    def _opens_by(self, side: int) -> tuple[float, float]:
        """By how much faster than the rest the way in which a mouth opens this skin goes as it goes toward the view at a side, and that one's comes: a face seen
        from the side opens its edge whole as long as it is there, so another has all of that where the two change, and nothing of its own."""
        if self._lips is not None:
            return 0.0, 0.0
        return (1.0, 1.0) if self._next_views[side].view._lips is None else (2.0, 2.0)

    def _bending_by(self, how: tuple) -> tuple:
        """All that bends what is laid on it in the way `how`, and the values that go with it."""
        way, pairs, _ = self._ways[how]
        sides = tuple(k for k, b in enumerate(self._next_views) if how in b.toward)
        if not sides:
            return way, pairs
        out = [self._part_of("left", how, sides, c) for c in range(len(pairs))]
        for k in sides:
            out += self._going(k, how)
        return Together((way, *(self._next_views[k].toward[how][0] for k in sides))), out

    def _going(self, side: int, how: tuple) -> list[Pair]:
        """The values of the `Toward` by which what is laid on it so goes to a side."""
        toward, others, what = self._next_views[side].toward[how]
        return [self._part_of("much", side, 0), self._part_of("much", side, 1), *(self._part_of("to", side, others, what, c) for c in range(len(toward) - 2))]

    def _feature_by(self, whose: str, k: int) -> tuple[np.ndarray, list[Pair]]:
        """What moves the points of a feature's piece, and by which values. Where a view beside it has the same piece it goes into that one's shape, of a mouth
        that is seen from the side into the half of it, else it goes with the skin that it lies on."""
        (_, verbs, matrix, rest, name), live = self._pieces[whose][k], self._live[whose]
        if name == CUT:
            of = ENDS if self.features.opens is None else OPENS
            columns, values = self._feature_by(whose, next(i for i, p in enumerate(self._pieces[whose]) if p[4] == of))
            return columns[self._along_lips(of)], values
        if name == ENDS:
            return self._ended_by(len(rest))
        columns, values, met = [], [], []

        def add(side: int, others: bool, what: str, on: Sequence[int], rows: np.ndarray, points: np.ndarray | None = None) -> None:
            """By so much as it goes there, these of the values of a feature, and of itself `points`."""
            if points is not None:
                columns.append(points)
                values.extend(self._part_of("much", side, i) for i in (0, 1))
            columns.append(rows)
            values.extend(self._part_of("to", side, others, what, c) for c in on)

        for side, b in enumerate(self._next_views):
            theirs, there = b.called(whose), lambda points, b=b: points @ b.M.T + b.t
            on = b.view._live.get(theirs, ())
            same = self._alike(whose, k, b)
            if same is not None and whose != "mouth":
                met.append(side)
                to = in_order(verbs, rest, there(same[3]))
                add(side, True, theirs, on, same[2][to][:, on], there(same[3][to]) - rest)
            elif same is not None:
                met.append(side)
                to, mine = self._along(name).on(b.view._along(name), b.swapped)
                add(side, True, theirs, on, same[2][to][:, on], there(same[3][to]) - rest + rest[mine] - rest)
                if np.any(mine != np.arange(len(mine))):
                    add(side, False, whose, live, (matrix[mine] - matrix)[:, live])
            elif whose == "mouth" and on and self.features.aside and not b.view.features.aside:  # it goes with the front of the open lips, of the upper or the lower one
                edge = self._along("mouth inside").at_the(.5)[[int(name == OPENS and i < OPENING.start + LOWER) for i in range(len(rest))]]
                to = self._along("mouth inside").on(b.view._along("mouth inside"), b.swapped)[0][edge]
                (_, _, own, at, _), (_, _, other, its, _) = (v._piece_of("mouth", "mouth inside") for v in (self, b.view))
                add(side, True, theirs, on, other[to][:, on], there(its[to]) - at[edge])
                add(side, False, whose, live, -own[edge][:, live])
            elif self._on_skin in b.toward:
                toward, others, what = b.toward[self._on_skin]
                w, its = rows(verbs, rest, toward), rows(verbs, rest, self._ways[self._on_skin][0])
                if whose == "mouth":  # the skin goes with that as it opens, and not the other way
                    its[:, OPENED:OPENED + len(self._opening())] = w[:, 2:][:, toward.opened[0]] = 0
                else:
                    its[:, OPENED:OPENED + len(self._opening())] *= self._opens_by(side)[0]
                if whose == "mouth" and not b.view.features.pieces:  # it goes out of sight past the edge of the face, where its front is
                    front = self._along("mouth inside").at_the(.5) if self.features.aside else slice(None)
                    _, inner, middle, at, _ = self._piece_of("mouth", "mouth inside")
                    w, its = (np.tile(rows(inner, at, way)[front].mean(0), (len(rest), 1)) for way in (toward, self._ways[self._on_skin][0]))
                    its[:, OPENED:OPENED + len(self._opening())] = 0
                    # closed, as the head has it turned: the first three values are that, the last where it is, and those between them its shapes
                    turn = np.array([c < 3 or c == matrix.shape[1] - 1 for c in live])
                    flat = np.c_[np.tile(middle[front][:, live].mean(0) * turn, (len(rest), 1)) - matrix[:, live], at[front].mean(0) - rest]
                    if name == OPENS:  # the opening closes at the edge of the face, and what is far out of that stands
                        i = np.arange(len(rest)) - OPENING.start
                        flat *= np.clip(np.minimum(i, OPENING.stop - OPENING.start - 1 - i) / 3, 0, 1)[:, None]
                    columns.append(flat)
                    values += [self._part_of("shut", side, what_, c) for what_, on_ in ((whose, live), (None, (0, 1))) for c in on_]
                elif whose != "mouth" and (b.view.features.aside or not b.view.features.pieces):  # on the far side of the face: it gets narrower and has no width where that comes
                    of = whose.removesuffix(" look")
                    _, white, middle, at, _ = self._pieces[of][0]  # all of an eye together, to the middle of its white
                    w, its = (np.tile(rows(white, at, way).mean(0), (len(rest), 1)) for way in (toward, self._ways[self._on_skin][0]))
                    columns.append(np.c_[np.tile(middle[:, self._live[of]].mean(0), (len(rest), 1)), -matrix[:, live], at.mean(0) - rest])
                    values += [self._part_of("flat", side, name_, c) for name_, on_ in ((of, self._live[of]), (whose, live), (None, (0, 1))) for c in on_]
                add(side, others, what, range(len(toward) - 2), w[:, 2:], w[:, :2])
                add(side, False, self._on_skin, range(len(self._ways[self._on_skin][1])), -its)
        own = [self._part_of("left", whose, tuple(met), c) if met else self._pairs[whose, c] for c in live]
        return np.concatenate([matrix[:, live], *columns], axis=1), [*own, *values]

    def _ended_by(self, n: int) -> tuple[np.ndarray, list[Pair]]:
        """What moves the points of the outline that the skin is seen in, `n` of them, the openings last (`Ending`)."""
        columns, values, live = [], [], self._live["mouth"]
        at = n - sum(len(e.rest) for e in self._endings.values())
        for side, e in self._endings.items():
            on, of = self._next_views[side].view._live.get("mouth", ()), len(e.rest)
            there = np.zeros((n, 3 * len(on) + 2 * len(live) + 4))
            its = e.theirs[:, on], e.to[:, on], np.tile(e.ahead[on], (of, 1)), e.own[:, live], -e.own[:, live], -e.apart, np.tile(e.way, (of, 1))
            there[at:at + of] = np.concatenate(its, 1)
            columns.append(there)
            values += [*(self._part_of(kind, side, True, "mouth", c) for kind in ("all", "to", "ahead") for c in on), *(self._pairs["mouth", c] for c in live),
                       *(self._part_of("to", side, False, "mouth", c) for c in live), *(self._part_of(kind, side, i) for kind in ("much", "steps") for i in (0, 1))]
            at += of
        return np.concatenate(columns, 1), values

    def _alike(self, whose: str, k: int, b: "Beside") -> tuple | None:
        """The same piece of a feature in a view beside this."""
        (_, verbs, _, _, name), nth = self._pieces[whose][k], sum(p[4] == self._pieces[whose][k][4] for p in self._pieces[whose][:k])
        same = b.view._piece_of(b.called(whose), b.called(name), nth)
        return same if same is not None and (whose == "mouth" or np.array_equal(same[1], verbs)) else None

    def _piece_of(self, whose: str, name: str, nth: int = 0) -> tuple | None:
        them = [p for p in self._pieces.get(whose, ()) if p[4] == name]
        return them[nth] if nth < len(them) else None

    def _along(self, name: str) -> Run:
        return Run.of(len(self._piece_of("mouth", name)[3]), self.features.aside)

    def _way(self, over: float, loose, tips, behind: bool = False, body: bool = False) -> tuple:
        """`body`: of a neck and shoulders alone, which lie on it."""
        how = over, behind, "body" if body else None if loose is None else len(self._ways)
        if how in self._ways:
            return how
        form = self.form if over == 1 and not behind else self.form.larger(over, FAR if behind else 1.0)
        if how == (1.0, False, None):
            form = form.edged(lambda q: np.broadcast_to((1.0, 0.0), (len(q), 2)))  # until it is known what it is drawn like (`_edges`)
        if loose is not None:
            way = Later(form, tips) if tips is not None else Tips(form, self.form)
        else:
            way = form
        late = None if loose is None else self._late(loose)
        way = Added(way, self._opening() if how == (1.0, False, None) else Pull(self._chin, .42 * self.form.radii[0]))
        if body:
            way = self._stand.below()
        elif loose is None and self._stand is not None and (behind or self._body is None):  # a hood behind a head lies on the shoulders
            way = self._stand.under(way, self._lowest)
        self._ways[how] = way, [self._own(Pair()) for _ in range(len(way))], late
        self._unsettled = True
        return how

    def _opening(self):
        """What moves the skin as the mouth opens: its chin, and seen from the side the lips and the jaw."""
        if self._lips is None:
            return Pull(self._chin, (JAWS * float(self.form.radii[0]), .42 * float(self.form.radii[0])))
        (x, y), b = self._lips[-1], float(self.form.radii[1])
        behind = float(self.form.centre[0]) - math.copysign(HINGE[0] * float(self.form.radii[0]), x - self._lips[0, 0])
        return Jaw(self._lips, (behind, y + HINGE[1] * b), self.features.high)

    def _poses(self, how) -> list:
        """Poses at the ends of what the drawing is good for, for which its curves are cut."""
        b = float(self.form.radii[1])
        return [self._pose(how, turn, Swung(0.0, -.1 * b * open_, (0.0, -.2 * b * open_), (0.0, .03 * b * open_)))[0] for turn, open_ in zip(POSES, (0, 0, 0, 1, 1, 1))]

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
        self._shows = {f"{s} eye" for s in places["eyes"]}  # what is seen in this view: the other eye is where it is on the far side
        out = {f"{s} eye": f.lifted([f.front(p).mean(0)])[0] for s, p in places["eyes"].items()}
        for a, b in (SIDES, SIDES[::-1]):
            if len(places["eyes"]) == 1 and f"{a} eye" in self._shows:
                out[f"{b} eye"] = out[f"{a} eye"] * (-1, 1, 1)
        if self._mouth_at is not None:
            out["mouth"] = f.lifted([self._mouth_at])[0]
            self._shows.add("mouth")
        return out | {"chin": f.lifted(f.front([self._chin]))[0]}

    def _others(self, places) -> dict:
        """Places besides these by which two views are laid on each other (`meets`): the nose, where it is said, and where the mouth ends, seen from the side at
        one end alone, for at the other it goes on."""
        out = {}
        if self.form.raised:
            out["nose"] = self.form.weights([self.form.centre + self.form.raised[0][0]])[0, :3]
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

    def _piece(self, p: Piece) -> VMobject:
        whose = p.part if isinstance(p.draws, Alike) else f"{p.part} look"
        verbs, outline, own, breaks = _as_cubics(bytes(np.asarray(p.draws.verbs, np.uint8)))
        matrix = np.concatenate(p.draws.columns, axis=1) if isinstance(p.draws, Alike) else p.draws.columns
        matrix = np.c_[matrix, np.ones(len(matrix))]
        rest = matrix @ np.array(self._rest_values[whose], float)
        h = VMobject(fill_color=p.colour, fill_opacity=p.filled, stroke_width=0)
        if p.line is not None:
            h.set_stroke(p.line.colour, p.line.width / STROKE_WIDTH_UNIT, p.line.opacity)
            h.node.cap, h.node.join = p.line.cap, p.line.join
        if p.share != 1:
            h.node.light_share = p.share, 1.0
        h._set_points(np.c_[own @ rest, np.zeros(len(own))], breaks=breaks)
        self._pieces.setdefault(whose, []).append((h, verbs, outline @ matrix, outline @ rest, p.name))
        self._bending.append(h)
        return h

    def __getitem__(self, name):
        """`face["left eye"]`, `face["mouth"]`, `face["chin"]`: a place to follow; `face["left eye iris"]`, `face["teeth"]`: what is drawn there."""
        if isinstance(name, str):
            if name in self._places:
                return self._places[name]
            if found := next((h for among in self._pieces.values() for h, *_, called in among if called == name), None):
                return found
        return super().__getitem__(name)

    def _before_edit(self, via: Mobject) -> None:
        if self._itself._head is not None:
            raise ValueError(f"{self!r} is one view of a head: say it of the head, `head.set(\"happy\")`, and every view of it does so")
        super()._before_edit(via)

    def _settle(self) -> None:
        """A view of a head does what that does."""
        real = self._itself
        head = None if real._head is None else real._head()
        if head is None:
            return super()._settle()
        head._unsettled, real._unsettled = head._unsettled or real._unsettled, False
        head._settle()

    # -- what follows from that ------------------------------------------------------------
    def _rest(self, name: str) -> tuple[float, float]:
        return tuple(map(float, self.form.at([self._middle[name]])[0]))

    def _write_out(self) -> None:
        does, (yaw, pitch) = self._decide(), self.form.view
        turn, stands = self._standing(does.turn, yaw + does.turn.yaw, pitch + does.turn.pitch)
        does = does._replace(turn=turn, stands=stands, lean=fold(leaning(yaw + turn.yaw, pitch + turn.pitch, turn.roll) - leaning(yaw, pitch, 0.0, math)))
        self._turn_body(turn, stands)
        self._lay(does, {c: v.node.read("value", 0) for c, v in self._said.items() if c[1][0] == "drawing"}, lambda late: self._later(does.turn, late))
        self._bend_features()
        self._swing(does)

    def _lay(self, does: Does, pose: Mapping, later: Callable[[Mapping], Turn]) -> None:
        """Has the drawing do it. `pose`: how much there is of each shape; `later`: the turn of what hangs, by the values it comes after by."""
        turn = self._turned = does.turn
        for inside, shown in self._linings:
            inside.tie(self._front, shown)
        values = self.features.values(pose, look=does.look, blink=does.blink, turn=turn, tall=does.tall, sits=self._sits)
        jaw = self._jaw(does.lean, pose, None if self._lips is None else values.get("mouth"), does.tall)
        if self._lips is None:
            self._place_spots(does, jaw)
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
            self._live[whose] = live
        for how, (way, pairs, late) in self._ways.items():
            if isinstance(way, UnderJaw) or how[2] == "body":
                below = self._upper(turn, does.stands), (self._collar_now(X), does.stands[1])
                pose_ = below if how[2] == "body" else ((turn, jaw), below)
            else:
                pose_ = (turn, later(late)) if late is not None else turn, jaw
            for t, m in zip(pairs, way.moves(*pose_)):
                write(t.node, "value", tuple(map(fold, m)))

    def _swing(self, does: Does) -> None:
        """Has the skin of a face seen from the side go with the lips as they are, on the way to another view too: the front of each lies on its edge."""
        if self._lips is None:
            return
        k = next(k for k, p in enumerate(self._pieces["mouth"]) if p[4] == "mouth inside")
        by = self._bent_as.get("mouth"), len(self._next_views), self._ways[self._on_skin][0]
        if self._swings is None or self._swings[0] != by:
            fronts = self._along("mouth inside").at_the(.5)
            (columns, moved), (way, goes) = self._feature_by("mouth", k), self._bending_by(self._on_skin)
            skin = way.weights(self._pieces["mouth"][k][3][fronts])
            skin[:, OPENED:OPENED + len(self._opening())] = 0
            self._swings = by, columns[fronts], moved, skin, goes
        _, lips, moved, skin, goes = self._swings
        read = lambda pairs: [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs]  # noqa: E731
        moved, goes = read(moved), read(goes)
        up, low = (tuple(fold(_sum(a, moved, i) - _sum(b, goes, i)) for i in (0, 1)) for a, b in zip(lips, skin))
        opening = self._opening()
        moves = opening.moves(Swung(0.0, 0.0, low, up))
        for t, m in zip(self._ways[self._on_skin][1][OPENED:], moves):
            write(t.node, "value", tuple(map(fold, m)))
        self._place_spots(does, Swung(*(fold(_sum(opening.weights(self._chin)[0], moves, i)) for i in (0, 1))))

    def _jaw(self, roll, pose: Mapping, mouth: Sequence | None = None, tall: float = 1.0) -> Swung:
        """The way the chin goes in a pose, down along the face as that is tilted, and the middle of each lip by the values `mouth` of that, where they are
        given. Of a face seen from the side the lips' middle is their front, and the chin goes with the lower one."""
        up = low = 0.0, 0.0
        if mouth is not None:
            matrix = self._piece_of("mouth", "mouth inside")[2]
            up, low = (tuple(fold(sum((float(matrix[k, c]) * mouth[c][i] for c in range(3, len(mouth) - 1) if matrix[k, c]), 0.0)) for i in (0, 1))
                       for k in self._along("mouth inside").at_the(.5))
        if self._lips is not None:
            opening = self._opening()
            moves = opening.moves(Swung(0.0, 0.0, low, up))
            return Swung(*(fold(_sum(opening.weights(self._chin)[0], moves, i)) for i in (0, 1)), low, up)
        down = self.features.jaw(pose)
        if tall != 1 and not _none(down):
            down = down * tall
        if _none(down) or _none(roll):
            return Swung(0.0, fold(-1.0 * X.lift(down)), low, up)
        return Swung(fold(X.sin(roll) * down), fold(-1.0 * X.cos(roll) * down), low, up)

    def _place_spots(self, does: Does, jaw: tuple) -> None:
        for n, (x, y) in zip(self._middle, self.form.at(list(self._middle.values()), does.turn, X)):
            if n == "chin":
                x, y = x + jaw[0], y + jaw[1]
            write(self._places[n].node, "translation", (fold(x), fold(y), 0.0))
            write(self._places[n].node, "angle", fold(does.lean))

    def _bend_features(self) -> None:
        """Has each feature go by the values it has now, and by those of the views beside it."""
        for whose in self._live:
            by = self._live[whose], *(b.view._live.get(b.called(whose)) for b in self._next_views)
            if by == self._bent_as.get(whose):
                continue
            self._bent_as[whose] = by
            for k, (h, verbs, _, rest, _) in enumerate(self._pieces[whose]):
                columns, pairs = self._feature_by(whose, k)
                shape = Bendable(verbs, rest, np.ones(int(np.sum(verbs == _V.CubicTo)), np.uint32), np.zeros((len(rest), 0)))
                values, by_ = [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs], Bent(self, (whose, k), np.eye(2), np.zeros(2))
                bend(h, by_, shape, columns, values, put=setattr if h._bent is None else write)
                outline = self.features.outlines.setdefault((whose, k), h.node.terms[0][0])
                for n in both(h.node):  # always the one, a copy's too, by which the net under it is known
                    n.terms = ((outline, n.terms[0][1]), *n.terms[1:])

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
        whose = how[0].removesuffix(" look")
        if whose in ("art", "body"):
            return None
        if (of := (whose, self._ways[self._on_skin][0], len(self._next_views))) not in self._comes:
            self._comes[of] = self._comes_to(whose)
        return self._comes[of]

    def _comes_to(self, part: str) -> tuple:
        """Where a feature comes to in each of its shapes, its lids up and down, with the head straight and turned: what is drawn on the head itself is
        moved by there, and a ring round the feature. So too where the head changes to a view beside this one."""
        how, opens, out = self._on_skin, self._opens(part), []
        sides = [b for b in self._next_views if how in b.toward]
        none = [np.zeros((len(b.toward[how][0]), 2)) for b in sides]
        for turned in ((0.0, 0.0, 0.0), *POSES):
            for jaw, places in opens.items():
                moved, points = self._there(turned, jaw, places)
                out.append((np.concatenate([moved, *none]), _ring(points)))
        for k, b in enumerate(sides):
            theirs, (toward, others, what), (turn, turned) = b.called(part), b.toward[how], b.turns
            has = b.view._opens(theirs) if any(p.part == theirs for p in b.view.features.pieces) else {}
            opened = slice(OPENED, OPENED + len(self._opening()))
            for n, (jaw, places) in enumerate(opens.items()):
                wide, them = list(has.items())[min(n, len(has) - 1)] if has else (Swung(0.0, 0.0), None)  # it opens as far in the one as in the other
                if has:  # the front of the lips is halfway between the two
                    jaw, wide = self._met_at(jaw, b.M, wide), b.view._met_at(wide, np.linalg.inv(b.M), jaw)
                moved, points = self._there(turn, jaw, places)
                its = b.view._there(turned, wide, them if has else places[:1], what)[0] @ b.M.T if others else moved
                left = moved / 2
                left[opened] = moved[opened] * (1 - self._opens_by(k)[0] / 2)
                half = np.concatenate([left, *none[:k], np.eye(2) / 2, its / 2, *none[k + 1:]])
                if has:
                    q = _ring(b.view._there(turned, wide, them)[1]) @ b.M.T + b.t
                    points = ((_ring(points)[:, None] + q) / 2).reshape(-1, 2)
                else:
                    at = self._there((0.0, 0.0, 0.0), Swung(0.0, 0.0), places)[1]
                    points = points + self._bending_by(how)[0].weights(at) @ half - self._ways[how][0].weights(at) @ moved
                out.append((half, _ring(points)))
        return tuple(out)

    def _met_at(self, jaw: Swung, M: np.ndarray, other: Swung) -> Swung:
        """A jaw where the view changes places with one that has the `other`, whose places `M` takes to its own."""
        return jaw if self._lips is None else jaw._replace(**{k: tuple(((np.array(getattr(jaw, k)) + M @ getattr(other, k)) / 2).tolist()) for k in ("low", "up")})

    def _opens(self, part: str) -> dict[tuple, np.ndarray]:
        """The places of a feature's outlines in all its shapes, in the head's own space, by how far the chin goes for them."""
        out = {}
        for says, places in self.features.comes_to(part, MOST):
            mouth = self.features.values(says, sits=self._sits, m=np).get("mouth") if "mouth" in self._pieces else None
            x, y, *lips = self._jaw(0.0, says, mouth) if self.features.jaw(says) else Swung(0.0, 0.0)  # what little closed lips do is not told apart
            jaw = Swung(float(fold(x)), float(fold(y)), *(tuple(float(fold(v)) for v in lip) for lip in lips))
            out.setdefault(jaw, []).append(np.c_[places, np.zeros(len(places))] + self._sits.get(part, 0.0))
        return {jaw: np.unique(np.concatenate(them), axis=0) for jaw, them in out.items()}

    def _there(self, at: Sequence[float], jaw: tuple, places: np.ndarray, how: tuple | None = None) -> tuple[np.ndarray, np.ndarray]:
        """What bends it by the way `how`, or what lies on its skin, in a pose, and where places of the head's own space are then."""
        how = self._on_skin if how is None else how
        pose, turn = self._pose(how, at, jaw)
        return self._ways[how][0].moved(*pose), np.array(self.form.at(places, turn), float)

    def _throws(self, path) -> bool:
        """The inside of its hair lies under that and throws nothing."""
        return path is not self._cut and not any(path is s for inside, _ in self._linings for s in inside.shapes)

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

    def _lamp(self, how, lamp) -> tuple | None:
        (what, way), turn = how, self._turned
        if what == "body" or what == "art" and way[2] == "body" or all(map(_none, turn[:2])):
            return None
        if self._body is None and self._stand is not None and self._stand.wide and self._head is None:
            return None  # its shoulders are drawn in one with it, and do not turn with it
        a, b, c, d, x, y = (self.node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
        size, det = self._size_seen(), a * d - b * c
        det = X.where(abs(det) > 1e-12, det, 1.0)
        if lamp.far:
            u, v, w = (lamp.read("translation", k) for k in range(3))
            la, lb, lc, ld = (lamp.parent.read_world(i) for i in (0, 1, 4, 5))
            u, v, middle = la * u + lc * v, lb * u + ld * v, (0.0, 0.0)
        else:
            u, v, w = lamp.read_world(12) - x, lamp.read_world(13) - y, lamp.read_world(14)
            middle = self.form.frame(turn, X)[1]
        way = (d * u - c * v) / det - middle[0], (a * v - b * u) / det - middle[1], w / size
        if not lamp.far and self._head is not None:
            up = way[2] - X.minimum(DEEP * float(self.form.radii[2]), .5 * way[2])
            way = FARTHER * way[0], FARTHER * way[1], FARTHER * up
        # Its tilt is seen in the drawing itself, which goes round in the plane with it: only its turn and its nod are not.
        tilt = (1.0, 0.0) if _none(turn.roll) else (X.cos(turn.roll), X.sin(turn.roll))
        own = self.form.light((tilt[0] * way[0] + tilt[1] * way[1], tilt[0] * way[1] - tilt[1] * way[0], way[2]), Turn(turn.yaw, turn.pitch), X)
        return tuple(map(fold, (tilt[0] * own[0] - tilt[1] * own[1] + middle[0], tilt[1] * own[0] + tilt[0] * own[1] + middle[1], own[2])))

    def _lamp_farther(self) -> float:
        return 1.0 if self._head is None else FARTHER

    def _stuff(self, path) -> str | None:
        """Skin on the head itself and its features; before it, behind it and what is loose: hair."""
        (what, how), inside = path._bent.how, any(path is s for lining, _ in self._linings for s in lining.shapes)
        if what == "body" or what == "art" and how[2] == "body":
            return super()._stuff(path)
        return "skin" if what != "art" or how == (1.0, False, None) and not inside else "hair"

    def _swells(self, path) -> bool:
        """Eyes, brows and a mouth are painted on the head."""
        return not any(path is h for them in self._pieces.values() for h, *_ in them)

    def _relief(self, points: np.ndarray) -> np.ndarray:
        """What stands out of a head and what lies deep in it, for light: the nose, the eyes' hollows, the cheeks beside the mouth."""
        r, out = float(self.form.radii[0]), np.zeros(len(points))
        parts = [(self.form.centre + at, min(high, NOSE * r), wide) for at, high, wide in self.form.raised]
        eyes = {n: np.array(self._rest(n)) for n in self._middle if n.endswith("eye") and n in self._shows}
        mouth, chin = (np.array(self._rest(n if n in self._middle else "chin")) for n in ("mouth", "chin"))
        for n, at in eyes.items():
            parts += [(at, -.10 * r, .20 * r), (at + .62 * (mouth - at) + .30 * (at - mouth) * (1, 0), .07 * r, .24 * r)]
        for at, high, wide in (*parts, (chin, .05 * r, .16 * r)):
            out += high * np.exp(-((points - at) ** 2).sum(1) / (2 * wide * wide))
        return out

    def _sheet(self, how) -> Sheet:
        if how == "body":
            return super()._sheet(how)
        way, pairs = self._bending_by(how)
        poses = [self._ways[how][0].moved(*p) for p in self._poses(how)]
        if them := [b.toward[how][0] for b in self._next_views if how in b.toward]:
            none = [np.zeros((len(toward), 2)) for toward in them]
            half = [np.concatenate([toward.halfway[0], *none[:k], toward.halfway[1], *none[k + 1:]]) for k, toward in enumerate(them)]
            poses = [*(np.concatenate([p, *none]) for p in poses), *half]
        up = getattr(self._ways[how][0], "over", None)

        def over(p) -> np.ndarray:  # what turns away goes behind what is nearer, and a neck behind all of its head
            out = -np.linalg.norm((p - self.form.centre) / self.form.radii[:2], axis=1)
            return out if up is None else out + 8 * up(p)

        edge = Together((way.ways[0], *(t.flat or t for t in way.ways[1:]))) if any(t.flat is not None for t in them) else None
        return Sheet(way, [(v.node.read("value", 0), v.node.read("value", 1)) for v in pairs], poses, over, edge)

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """Points of a drawing of it, at this line of the script."""
        self._settle()
        whose, k = how
        if whose == "body":
            return super()._posed(how, points, path)
        if whose == "art":
            way, pairs = self._bending_by(k)
            return points + way.weights(points) @ now([v for t in pairs for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)
        columns, pairs = self._feature_by(whose, k)
        return points + columns[_four(self._pieces[whose][k][1])] @ now([v for t in pairs for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)


class Beside(NamedTuple):
    """A view beside another in a head: `M`, `t` take its places to that one's; `swapped`: its left is that one's right. `toward`: for each way in which
    something is laid on that one the `meets.Toward` by which it goes to this one, whether the values of that are this one's, and by which name. `turns`: how
    that one and this are turned where the two change."""

    view: "Face"
    M: np.ndarray
    t: np.ndarray
    swapped: bool
    toward: Mapping[tuple, tuple]
    turns: tuple[Turn, Turn]

    def called(self, name: str) -> str:
        """What this view calls a feature of the other."""
        side, _, rest = name.partition(" ")
        return f"{SIDES[1 - SIDES.index(side)]} {rest}" if self.swapped and side in SIDES else name


class _Outline(NamedTuple):
    """An outline."""

    verbs: object
    points: np.ndarray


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


def _sum(row: np.ndarray, values: Sequence[tuple], i: int):
    """What the values, an x and a y each, come to by this row of how much there is of each."""
    return sum((float(w) * v[i] for w, v in zip(row, values) if w), 0.0)


def _ring(points: np.ndarray) -> np.ndarray:
    """The places round all of these."""
    from scipy.spatial import ConvexHull

    return points[ConvexHull(points).vertices]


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
        out.append(Drawn(verbs, points, _numbers(h, "fill_color"), *_numbers(h, "fill_opacity"), _line(h)))
    return tuple(out)


def _line(h: Mobject) -> Line | None:
    """The line along a path, None where it has none."""
    (wide,), (drawn,) = (_numbers(h, name) for name in ("stroke_width", "stroke_opacity"))
    wide *= float(line_scale(owner_of(h)))
    return Line(_numbers(h, "stroke_color"), wide, drawn, h.node.cap, h.node.join) if wide * drawn > 0 else None


def _numbers(h: Mobject, name: str) -> tuple[float, ...]:
    v = h.node.base(name)
    return tuple(float(fold(x)) for x in (v if isinstance(v, tuple) else (v,)))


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
        filled = [_numbers(h, "fill_opacity")[0] > 0 for h in paths]
        if len(paths) > 1:
            said = {"iris": _numbers(paths[1], "fill_color" if filled[1] else "stroke_color")} | said
            if filled[0]:
                said = {"white": _numbers(paths[0], "fill_color")} | said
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
