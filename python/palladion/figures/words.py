"""What a pose may say of a solid figure, in the drawn figures' words, and what each of a face's words is made of.

Four layers, each defined by the one below: expressions (`rig.face.EXPRESSIONS`, one table for drawn and solid faces); the shapes of a feature
(`EYES`, `BROWS`, `MOUTHS`, here as poses of the layer below); face controls (`FACE`, the 52 names of ARKit and what they lack); and the figure's
own controls, which its card names. A figure's card may give its own shapes and expressions."""

from __future__ import annotations

import warnings
from typing import Callable, Mapping

from palladion.rig import breath, feels
from palladion.rig.face import EXPRESSIONS
from palladion.rig.grips import CURLS, GRIPS
from palladion.rig.grips import HANDS as DRAWN
from palladion.expr import call_site
from palladion.rig.holding import Thing, lay, worn
from palladion.rig.pose import Controls, Pose, _number, _told
from palladion.rig.skeleton import SIDES, _near

from .tape import np

_SAID: dict = {}  # what was warned of, once for each line
#: How a hand is held (`rig.grips`), of one whose fingers go straight on from it where they are not bent (`figure._Hand`). Loose, by its side, the fingers close a little more from the first to the last, and
#: the thumb lies beside the first; open, they are a little apart and not quite straight.
HANDS: dict[str, dict] = {
    **DRAWN,
    "relaxed": dict(index=(.14, .23, .10), middle=(.19, .28, .12), ring=(.24, .33, .15), pinky=(.28, .38, .17), thumb=(-.24, .36, .10), spread=.02),
    "open": dict(index=(.0, .10, .06), middle=(.05, .14, .08), ring=(.07, .16, .09), pinky=(.05, .17, .10), thumb=(-.12, -.04, .02), spread=.11),
}
#: How much more a loose one closes that hangs by its side.
HANGING = dict(index=(.12, .24, .08), middle=(.17, .28, .10), ring=(.21, .30, .11), pinky=(.24, .30, .12), thumb=(.06, .06, .16), spread=(-.03,))
#: And a loose one that goes up, its palm shown to somebody.
RAISED = dict(index=(.05, .16, .09), middle=(.12, .22, .12), ring=(.17, .26, .14), pinky=(.16, .28, .15), thumb=(-.02, .10, .08), spread=.075)

#: The face controls that have two sides: `mouthSmile` is both, `mouthSmileLeft` one. Those of ARKit first, ours after them.
SIDED = ("eyeBlink", "eyeWide", "eyeSquint", "eyeLookUp", "eyeLookDown", "eyeLookIn", "eyeLookOut", "cheekSquint", "browDown", "browOuterUp", "noseSneer",
         "mouthSmile", "mouthFrown", "mouthDimple", "mouthStretch", "mouthPress", "mouthUpperUp", "mouthLowerDown",
         # the upper lid's line and the lower one's, falling to the outside; the brow drawn in, its outer end down, its inner end up alone;
         # a cheek alone; the corner of the mouth drawn in
         "eyeLidFall", "eyeLidLowFall", "browIn", "browOuterDown", "browInnerLift", "cheekPuffOne", "mouthNarrow",
         # how far the tears of an eye are: at .2 it is full, each whole number is one that has run down (`tears.py`)
         "tears")
WHOLE = ("browInnerUp", "cheekPuff", "jawOpen", "jawForward", "jawLeft", "jawRight", "mouthClose", "mouthFunnel", "mouthPucker", "mouthLeft", "mouthRight",
         "mouthRollLower", "mouthRollUpper", "mouthShrugLower", "mouthShrugUpper", "tongueOut",
         # the lips rolled out; the mouth turned as a whole, up at her left; pupils wide (1) or small (-1)
         "mouthRollOut", "mouthTurn", "pupil")
FACE = tuple(n + s for n in SIDED for s in ("Left", "Right")) + WHOLE
#: Controls of the lids that a blink takes the place of.
LIDS = ("eyeWide", "eyeSquint", "eyeLookUp", "eyeLookDown", "eyeLidFall", "eyeLidLowFall")

EYES: dict[str, dict] = {
    "rest": {}, "wide": {"eyeWide": 1.0}, "smile": {"eyeSquint": .7, "cheekSquint": .5}, "glad": {"eyeBlink": .54, "eyeSquint": 1.6, "cheekSquint": 1.0},
    "shut": {"eyeBlink": 1.0}, "low": {"eyeBlink": .45}, "narrow": {"eyeBlink": .28, "eyeSquint": .9},
    "angry": {"eyeLidFall": -.8, "eyeSquint": .4, "eyeBlink": .10}, "sad": {"eyeLidFall": .8, "eyeBlink": .14, "eyeSquint": .15},
}
BROWS: dict[str, dict] = {
    "rest": {}, "up": {"browInnerLift": .9, "browOuterUp": 1.0}, "glad": {"browInnerLift": .35, "browOuterUp": .45},
    "lazy": {"browInnerLift": .5, "browOuterUp": .15}, "sad": {"browInnerLift": 1.0, "browOuterDown": .5, "browIn": .5},
    "afraid": {"browInnerLift": 1.2, "browOuterUp": .35, "browIn": .8}, "angry": {"browDown": 1.0, "browIn": .9, "browOuterUp": .35},
    "low": {"browDown": .8, "browIn": .5},
}
MOUTHS: dict[str, dict] = {
    "rest": {}, "smile": {"mouthSmile": .7, "mouthDimple": .2}, "grin": {"mouthSmile": .95, "mouthUpperUp": .55, "jawOpen": .16, "mouthLowerDown": .2},
    "laugh": {"mouthSmile": 1.0, "mouthUpperUp": .5, "jawOpen": .62, "mouthLowerDown": .2}, "frown": {"mouthFrown": .8, "mouthShrugLower": .4},
    "smirk": {"mouthSmileLeft": .35, "mouthFrownRight": .35, "mouthPress": .5, "mouthLeft": .3}, "sly": {"mouthSmileLeft": .85, "mouthDimpleLeft": .4, "mouthPressRight": .3},
    "pout": {"mouthRollOut": 1.6, "mouthNarrow": .5, "mouthFrown": .7},
    "sneer": {"noseSneerLeft": 1.0, "noseSneerRight": .3, "mouthUpperUpLeft": 1.0, "mouthUpperUpRight": .3, "mouthFrown": .3},
    "press": {"mouthPress": 1.0, "mouthRollUpper": 1.0, "mouthRollLower": 1.0, "mouthShrugLower": .3},
    "snarl": {"noseSneer": 1.0, "mouthUpperUp": 1.0, "mouthLowerDown": .8, "mouthStretch": .4, "jawOpen": .05},
    "oh": {"jawOpen": .45, "mouthFunnel": .9}, "wail": {"jawOpen": .45, "mouthFrown": .9, "mouthStretch": .8, "mouthLowerDown": .5, "mouthUpperUp": .3},
    "yawn": {"jawOpen": 1.0, "mouthFunnel": .5, "mouthUpperUp": .2},
    # As it says a sound: what a spoken line is made of (`rig.speech`).
    "ah": {"jawOpen": .72, "mouthLowerDown": .25, "mouthUpperUp": .15}, "eh": {"jawOpen": .46, "mouthStretch": .35, "mouthLowerDown": .40, "mouthUpperUp": .30},
    "uh": {"jawOpen": .42, "mouthLowerDown": .20, "mouthUpperUp": .10}, "ee": {"jawOpen": .16, "mouthStretch": .60, "mouthSmile": .12, "mouthLowerDown": .32, "mouthUpperUp": .22},
    "aw": {"jawOpen": .55, "mouthFunnel": .75, "mouthNarrow": .15}, "oo": {"jawOpen": .12, "mouthPucker": .75, "mouthFunnel": .45}, "er": {"jawOpen": .26, "mouthFunnel": .45, "mouthNarrow": .30, "mouthLowerDown": .25},
    "mm": {"mouthPress": .35, "mouthRollUpper": .30, "mouthRollLower": .35, "mouthClose": .12}, "ff": {"jawOpen": .06, "mouthRollLower": .85, "mouthUpperUp": .45},
    "th": {"jawOpen": .14, "tongueOut": .35, "mouthLowerDown": .35, "mouthUpperUp": .25}, "ss": {"jawOpen": .07, "mouthStretch": .25, "mouthLowerDown": .32, "mouthUpperUp": .14},
    "sh": {"jawOpen": .07, "mouthFunnel": .75, "mouthNarrow": .20, "mouthLowerDown": .30, "mouthUpperUp": .30}, "ll": {"jawOpen": .24, "mouthLowerDown": .22, "mouthUpperUp": .10},
    "kk": {"jawOpen": .20, "mouthLowerDown": .22},
}

#: The numbers of a joint of the body: turned to its left, raised, tilted to its right, and out of its place to its left, forward and up.
JOINT = ("turn", "nod", "tilt", "x", "y", "z")
BODY = ("hips", "chest", "neck", "head")
DOWN_FOR = {"blink": 0.0, "look x": 0.0, "look y": 0.0, "breath": 0.0}


#: How far from the middle of a face what is looked at in it lies: its eyes and the corners of its mouth.
_FACE_WIDE = .045


class Follows:
    """The place of a thing of the scene, or a point said by values that change: numbers for a plain question, expressions for a scene."""

    def __init__(self, of, by=(0.0, 0.0, 0.0)):
        self.of, self.by = getattr(of, "_real", of) if hasattr(of, "get_center") else tuple(of), by
        self.eye = self.of if hasattr(self.of, "_stands_now") else None  # a camera
        if hasattr(self.of, "_looked_at"):  # a whole figure is met by its head, and goes on being so wherever that goes
            self.of = self.of._looked_at()
        if hasattr(self.of, "_stays"):
            for still in ("looks", True):  # at hand should the two look at each other
                self.of.figure._part(self.of.name, still)

    def __call__(self, t):
        from palladion import expr as X

        if not isinstance(t, X.Expr):
            return self.now()
        if hasattr(self.of, "_stays"):
            return self.beside(self.of._stays())
        return self.beside(tuple(self.of.live.get_center())[:3] if hasattr(self.of, "get_center") else self.of)

    def beside(self, p):
        """A look may go beside a thing."""
        return tuple(a + b if b else a for a, b in zip(p, self.by))

    def now(self):
        """Where it is at this line of the script."""
        from palladion.rig.reads import now

        if self.eye is not None:
            return self.beside(tuple(self.eye._stands_now()))
        return now(self.beside(tuple(self.of.get_center())[:3] if hasattr(self.of, "get_center") else self.of), "a place")

    def __eq__(self, other):
        return isinstance(other, Follows) and self.by == other.by and (self.of is other.of or isinstance(self.of, tuple) and isinstance(other.of, tuple) and len(self.of) == len(other.of) and all(a is b for a, b in zip(self.of, other.of)))

    def __hash__(self):
        return hash(tuple(map(id, self.of)) if isinstance(self.of, tuple) else id(self.of))


class Goal:
    """A place that a hand goes to or a gaze: a name of the figure's own (`"mouth"`), a point of the scene, a thing of the scene, which it goes on
    being on wherever that goes, or what gives a point for seconds. `on`: the limb that is put there, if it isn't looked at."""

    passes = False  # whether a hand only comes by it, on its way round a thing
    springs = False  # whether it is where a tool springs back to from what it hit
    own = ()  # the parts of the figure's own body, but for its hands, that it goes with now or then (`stage.Figure._by_own`)
    lay = None  # of a place on a thing in a hand, how that lay when it was said (`rig.holding.lay`)
    wide = 0.0  # of something looked at, how far from its middle the eyes wander on it, in the scene's units

    def __init__(self, at, on: str | None = None):
        from palladion.expr import Expr

        if hasattr(at, "get_center"):
            if on is not None:
                worn(at)
            at = Follows(at)
        elif not isinstance(at, str) and not callable(at):
            at = tuple(at)
            if len(at) != 3:
                raise ValueError(f"a place is a point (x, y, z), a thing of the scene or a name of the figure's own, not {at!r}")
            at = Follows(at) if any(isinstance(v, Expr) for v in at) else tuple(float(v) for v in at)
        self.at = at
        #: Whether it is a mere point of the scene: a hand up there drifts and beats time, one that is on a thing stays with that.
        self.point = isinstance(at, tuple)
        #: The hand or foot on it. A thing that this hand holds is elsewhere for it than for a look or for the other hand (`holding.Held`).
        self.on = on if isinstance(at, Follows) else None

    def across(self):
        """Half the size of the thing, along the scene's three ways as it is at this line of the script, or None of what has none."""
        thing = self.at.of if isinstance(self.at, Follows) else None
        if not hasattr(thing, "get_zenith"):
            return None
        from palladion.rig.reads import now

        try:
            ends = [now(tuple(end())[:3], "a size")[i % 3] for i, end in enumerate((thing.get_right, thing.get_top, thing.get_zenith, thing.get_left, thing.get_bottom, thing.get_nadir))]
        except (TypeError, ValueError, NotImplementedError):
            return None
        return tuple(abs(float(a - b)) / 2 for a, b in zip(ends, ends[3:]))

    def __eq__(self, other):
        return isinstance(other, Goal) and self.at == other.at and self.on == other.on

    def __hash__(self):
        return hash((self.at, self.on))

    def __repr__(self):
        return repr(self.at) if not callable(self.at) else "what moves"


def _way(name: str, v, side: str | None):
    """A direction as three numbers in the body's own ways: to its left, forward, up."""
    named = {"forward": (0, 1, 0), "back": (0, -1, 0), "up": (0, 0, 1), "down": (0, 0, -1), "left": (1, 0, 0), "right": (-1, 0, 0)}
    if side in ("left", "right"):
        named |= {"in": named["right" if side == "left" else "left"], "out": named[side]}
    if isinstance(v, (str, Mapping)):
        some = {v: 1.0} if isinstance(v, str) else v
        if wrong := [k for k in some if k not in named]:
            raise ValueError(f"{name}: a way is one of {', '.join(named)}, several with how much of each, or (left, forward, up), not {wrong[0]!r}")
        v = sum(float(m) * np.array(named[k], float) for k, m in some.items())
    v = np.array(v, float)
    if v.shape != (3,) or not np.linalg.norm(v) > 1e-9:
        raise ValueError(f"{name}: a way is (left, forward, up), not all of them 0")
    return v / np.linalg.norm(v)


def _force(name: str, v, usual: str, side: str | None) -> tuple:
    """A force as three numbers in the body's own ways, 1 as hard as it can: how hard, the `usual` way, or a way, or several with how much of each."""
    if v is None or isinstance(v, bool) or isinstance(v, int | float):
        v = {usual: float(v or 0.0)}
    if isinstance(v, str):
        v = {v: 1.0}
    hard = float(np.linalg.norm([float(x) for x in (v.values() if isinstance(v, Mapping) else v)]))
    return tuple((hard * _way(name, v, side)).tolist()) if hard > 0 else (0.0, 0.0, 0.0)


class SolidControls(Controls):
    """What the poses of a solid figure may speak of. `own`: the names of the rig's own controls, for the last correction. `words`: numbers of
    the face that this figure alone has. `has`: the face controls that its card gives a meaning, if not all: a pose that says another of them, or
    a shape made of others alone, shows nothing, and a warning says so. So it does where a pose speaks of a finger that isn't among `fingers`."""

    def __init__(self, *, expressions: Mapping | None = None, shapes: Mapping[str, Mapping[str, dict]] | None = None, hands=("right", "left"), places=(), own=(), feet=(), words=(), has=None, fingers=CURLS, key_sides=("L", "R"), sees: bool = True, limbs: Mapping[str, bool] | None = None, heads=(), aloft: str | None = None):
        shapes = shapes or {}
        self.shapes = {"eyes": {**EYES, **shapes.get("eyes", {})}, "brows": {**BROWS, **shapes.get("brows", {})}, "mouth": {**MOUTHS, **shapes.get("mouth", {})}}
        eyes, brows = ({f"{s} {p}": tuple(self.shapes[p + "s"]) for s in SIDES} for p in ("eye", "brow"))
        self.hands, self.feet, self.places, self.own = tuple(f"{s} hand" for s in hands), tuple(feet), set(places), set(own)
        held = {h: tuple(HANDS) for h in self.hands}
        face = {**eyes, **brows, "mouth": tuple(self.shapes["mouth"])}
        super().__init__(None, face, pairs={"eyes": tuple(eyes), "brows": tuple(brows)}, whole={"face": {**EXPRESSIONS, **(expressions or {})}}, alone="face",
                         numbers={"face": {**DOWN_FOR, **dict.fromkeys((*FACE, *words), 0.0)}})
        self.words, self.has, self.key_sides = set(words), None if has is None else set(has), dict(zip(("left", "right"), key_sides))
        self.fingers = tuple(fingers)
        self.drawings |= held
        if held:
            self.pairs["hands"] = self.hands
        self.grounds: frozenset = frozenset()  # those of its own places that go with no bone, as where it takes its food from the ground
        self.never: Mapping[str, str] = {}  # words that others of its body have and that mean nothing on this one, each with what it says to that
        self.sees = sees  # whether it has eyes and a head to look with
        self.aloft = aloft  # what is answered to who seats one that never lands
        self.heads = tuple(heads)  # the places that go with its head, which that puts on things
        #: Limbs that are put somewhere.
        self.rests: tuple = ()  # what of its body can rest on a thing (`leaning.names`)
        self.more = dict(limbs or {})  # those that this figure alone has, and what the end of each does (`limbs.Limb.ends`)
        if both := self.more.keys() & {*self.hands, *self.feet, *BODY, *self.places, *self.drawings, "gaze", "face", "hands"}:
            raise ValueError(f"the card calls a limb {sorted(both)[0]!r}, which poses have as something else")
        self.limbs = (*self.hands, *self.feet, *self.more)

    def names(self):
        n = self.numbers["face"]
        return [*self.whole["face"], *self.pairs, *self.drawings, *BODY, *(f"{s} shoulder" for s in SIDES), *(f"{s} elbow" for s in SIDES), *self.feet, *self.more, *(f"{f.split(' ')[0]} knee" for f in self.feet), *self.words, *["gaze"] * self.sees, "startled", "greets", *_FEELS, *(k for k in n if " " not in k), *SIDED, "look"]

    def named(self, name):
        if name in ("face", "gaze", "startled", "greets", breath.BREATH, *_FEELS):
            return (*self.parts["face"], "face") if name == "face" else (name,)
        if name in self.pairs or name in self.drawings:
            return self.pairs.get(name, (name,))
        if name in SIDED:
            return name + "Left", name + "Right"
        if name in self.words or name in _FACE:
            return (name,)
        return (name,) if name in BODY or name in self.limbs or name in self.rests or name.split(" ")[-1] in ("shoulder", "elbow", "knee") or name in self.own else self._none(name)

    def _none(self, name):
        if name in self.never:
            raise KeyError(f"a pose of this figure can't speak of {name!r}: {self.never[name]}")
        raise KeyError(f"a pose of this figure can't speak of {name!r}: {_near(name, (*self.names(), *self.own))}")

    @property
    def has_face(self) -> bool:
        """Whether a control moves something of its face: words of its own may be of its body, and tears run down one that is still."""
        return self.has is None or bool(self.has - self.words - {"tearsLeft", "tearsRight"})

    def lacks(self, name: str, shape: str | None = None) -> bool:
        """Whether nothing of a word shows on this figure: of a face control, or of a feature's shape."""
        if self.has is None:
            return False
        if shape is None:
            return not {name, name + "Left", name + "Right"} & self.has
        says = self.shapes[name][shape]
        return bool(says) and all(not n.startswith("key:") and self.lacks(n) for n in says)

    def has_finger(self, finger: str) -> bool:
        """Whether a word for one finger, or for how far they are apart, shows on its hands."""
        return finger in self.fingers or finger == "spread" and bool(self.fingers)

    @staticmethod
    def _nothing(what: str) -> None:
        """At the line that says it, since what a stand-in shows the one that takes its place may lack."""
        warnings.warn_explicit(f"this figure hasn't what {what} moves, and nothing shows of it", UserWarning, *call_site(), registry=_SAID)

    def _shows(self, name, v):
        """Warns of what this figure can't show: one script may be played by several."""
        if name in self.words:
            if self.lacks(name) and not (isinstance(v, (int, float)) and v == 0):
                self._nothing(repr(name))
        elif not self.has_face:
            part = name if name == "mouth" else name.split(" ")[-1].rstrip("s") + "s"
            if part in ("eyes", "brows", "mouth"):
                asks = v != "rest" and not any(n != "rest" and n in self.shapes[part] and not self.lacks(part, n) for n in ([v] if isinstance(v, str) else v if isinstance(v, Mapping) else ()))  # a shape of tears shows
            else:
                asks = name == "face" and v or (name in _FACE or name in SIDED) and self.lacks(name)
            if asks:
                warnings.warn_explicit(f"this figure has no face that acts, and nothing shows of {name!r}: it speaks by its head, its body and its own words", UserWarning, *call_site(), registry=_SAID)
        elif name in _FACE or name in SIDED:
            if self.lacks(name):
                warnings.warn(f"this figure's own face has no {name!r}: it shows in a drawing of yours that reads `.control({name!r})`, and in nothing else. It has {', '.join(sorted({n.removesuffix('Left').removesuffix('Right') for n in self.has if ':' not in n}))}", stacklevel=5)
        elif name.split(" ")[-1].rstrip("s") in ("eye", "brow") or name == "mouth":
            part = "mouth" if name == "mouth" else name.split(" ")[-1].rstrip("s") + "s"
            for shape in [v] if isinstance(v, str) else v if isinstance(v, Mapping) else ():
                if shape in self.shapes[part] and self.lacks(part, shape):
                    warnings.warn(f"this figure can't show {name}: {shape!r}, for its card has none of {', '.join(self.shapes[part][shape])}", stacklevel=5)

    def told(self, says: Mapping[str, object], number: Callable = _number, figure=None) -> dict:
        face, out = {}, {}
        known = {*self.whole["face"], *self.parts["face"], "eyes", "brows", *(n for n in self.numbers["face"] if " " not in n), *self.words, "look"}
        for name, v in says.items():
            if isinstance(v, Mapping) and ("against" in v or "press" in v and name in self.rests and name not in known):  # on the face of a thing (`leaning`)
                v, its = self._against(name, v, number)
                out |= its
                if not v:
                    continue
            if name == "blink" and isinstance(v, bool):
                if "gaze" not in says:
                    raise ValueError(f"blink: {v} says whether it blinks as it looks elsewhere, and this pose has no \"gaze\"; an act's `blinks=(...)` places blinks")
            elif name == breath.BREATH and isinstance(v, (str, Mapping)):  # how it breathes, as a drawn figure is told; a number is how full its chest is
                out |= breath.told(v, number)
            elif name == "face":
                self._shows(name, v)
                face |= _told(v)
            elif name in known:
                self._shows(name, v)
                face[name] = v
            elif name in SIDED:
                self._shows(name, v)
                face |= {name + "Left": v, name + "Right": v}
            elif name in ("turn", "nod", "tilt"):
                out["head", name] = number(name, v)
            elif name == "gaze":
                out["gaze", "at"] = self._gaze(v if says.get("blink") is not False else {**(v if isinstance(v, Mapping) else {"at": v}), "blink": False})
            elif name in ("startled", "greets"):  # no state but something that happens, at the pose's moment (`looks.happens`)
                out["gaze", name] = number(name, v)
            elif name in _FEELS:  # and how one comes to a feeling (`rig.feels`)
                if name == "hides" and "feels" not in says:
                    raise ValueError("hides: how much of what it feels it keeps to itself is said with that, {'feels': 'sad', 'hides': .7}")
                out |= feels.told(name, v, self.whole["face"], number)
            elif name in self.limbs or name == "hands":
                for h in self.pairs.get(name, (name,)):
                    if isinstance(v, Mapping) and "joins" in v:  # another's hand (`hand_in_hand`)
                        from . import hand_in_hand

                        rest, its = hand_in_hand.told(figure, h, v)
                        out |= self._limb(h, rest, number) | its
                        continue
                    out |= self._limb(h, v, number)
            elif name in BODY:
                out |= self._joint(name, v, number)
            elif name.endswith(" shoulder"):
                v, on = self._wears(name, v)
                self._parts(name, v, ("up", "forward", "wears"))
                out |= on | {(name, k): number(name, x) for k, x in v.items()}
            elif name.endswith((" elbow", " knee")):
                out |= {(name, k): x for k, x in zip(("x", "y", "z"), _way(name, v, name.split(" ")[0]))}
            elif name in self.own:
                out |= self._control(name, v, number)
            else:
                self._none(name)
        return super().told(face, number, figure) | out if face else out

    def face_says(self, says: Mapping) -> dict:
        """The controls of an expression or of features' shapes, with no word of what this figure can't show."""
        return super().told(says, _number, None)

    @staticmethod
    def _parts(name, v, among):
        if not isinstance(v, Mapping) or (odd := [k for k in v if k not in among]):
            raise ValueError(f"{name!r}: a pose says {', '.join(among)} of it, {{{among[0]!r}: ...}}, not {odd[0] if isinstance(v, Mapping) else v!r}")

    def _joint(self, name, v, number):
        v = {"at": None} if v is None and name in ("hips", "head") else v
        v, out = self._wears(name, v)
        self._parts(name, v, ("turn", "nod", "tilt", "shift", "wears", *(("at", "by") if name == "hips" else ("at", "with", "by") if name == "head" else ())))
        out |= {(name, k): number(name, x) for k, x in v.items() if k in ("turn", "nod", "tilt")}
        if name == "hips" and "at" in v and self.aloft:
            raise ValueError(self.aloft)
        if "at" in v and v["at"] is None:  # it stands up, or the head is let go (`Figure.on_goals`)
            out[name, ("off",)] = 1.0
        elif name == "head" and any(k in v for k in ("at", "with", "by")):
            out |= self._touches(v, number)
        elif "at" in v:
            if isinstance(v["at"], str):
                raise ValueError(f"hips: it sits on a thing of the scene or at a point, not at {v['at']!r}")
            out |= self._put(name, v["at"], v.get("by"), number)
        return out | ({(name, k): number(name, x) for k, x in zip("xyz", v["shift"], strict=True)} if "shift" in v else {})

    @staticmethod
    def _wears(name, v) -> tuple:
        """What a part of the body has on it from then on, and what else is said of it."""
        if not isinstance(v, Mapping) or "wears" not in v:
            return v, {}
        thing, at = v["wears"] if isinstance(v["wears"], tuple | list) else (v["wears"], (0.0, 0.0, 0.0))
        if thing is not None and not hasattr(thing, "live"):
            raise ValueError(f"{name}: what it wears is a thing of the scene, one with where its middle is from there, (hat, (0, 0, .2)), or None for nothing any longer, not {thing!r}")
        return {k: x for k, x in v.items() if k != "wears"}, {(name, ("holds", None if thing is None else Follows(Thing(thing).of, tuple(float(x) for x in at)))): 1.0}

    def _against(self, name, v, number) -> tuple:
        """What is said of a part that rests on a thing, `against`, where on that, `at`, how softly, `press`, and how hard it works at it, `pushes`; and what else is said of the part."""
        v = dict(v)
        if name in self.hands and "press" not in v and v["against"] is not None and "at" not in v:  # a hand laid on a thing is on that side of it that it comes from
            return {**{k: x for k, x in v.items() if k != "against"}, "at": v["against"]}, {}
        if name not in self.rests:
            raise ValueError(f"{name}: what rests `against` a thing is one of {', '.join(self.rests) or 'none: this card names no body'}{', or a hand' if self.hands else ''}; " + ("an arm or a leg goes where its hand or foot is put, `at`, and its knee as that is told to go out" if name.split(" ")[-1] in ("elbow", "knee", "foot") else f"not {name!r}"))
        if "against" not in v:
            raise ValueError(f"{name}: `press` is how softly it rests against something, so say `against` what")
        thing, at, out = v.pop("against"), v.pop("at", None), {}
        if thing is None:
            out[name, ("leaves",)] = 1.0
        elif not hasattr(thing, "get_center"):
            raise ValueError(f"{name}: it rests against a thing of the scene or a part of another figure, or against None, by itself again, not {thing!r}")
        else:
            out[name, ("against", goal := Goal(thing, on=name))] = 1.0
            out[name, ("press",)] = number(name, v.pop("press", None) if v.get("press") is not None else .3)
            if at is not None:
                out[name, ("where", goal, at if hasattr(at, "get_center") else tuple(float(x) for x in at))] = 1.0
        v.pop("press", None)
        if "pushes" in v:
            out[name, ("pushes",)] = number(name, v.pop("pushes") or 0.0)
        return v, out

    def _touches(self, v, number) -> dict:
        """A place of the head on something of the scene."""
        if "at" not in v:
            raise ValueError(f"head: `{'with' if 'with' in v else 'by'}` goes with what a place of it is put on, `at`: {{\"head\": {{\"at\": flower, \"with\": \"mouth\"}}}}")
        part = v.get("with", "mouth" if "mouth" in self.heads or not self.heads else self.heads[0] if len(self.heads) == 1 else None)
        if part not in self.heads:
            raise ValueError(f"head: what of it is put there is said `with` one of its places, {', '.join(self.heads) or 'and the card of this figure has none on its head ([places])'}" + (f", not {part!r}" if part else ""))
        if isinstance(v["at"], str) and v["at"] not in self.grounds:
            raise ValueError(f"head: it goes to a thing of the scene or to a point, not to {v['at']!r}, a place of its own; have the hand come to the head: {{\"right hand\": {{\"at\": {part!r}}}}}")
        return {(n, (*w, part) if w[0] == "on" else w): x for (n, w), x in self._put("head", v["at"], v.get("by"), number).items()}

    def _control(self, name, v, number):
        self._parts(name, v, ("shift", "turn", "scale"))
        return {(name, (k, i)): number(name, x) for k, xs in v.items() for i, x in enumerate(xs)}

    def _gaze(self, v):
        if not self.sees:
            raise ValueError("gaze: this figure has no eyes that its card names ([eyes]: a `bone`, or `left` and `right`), so it looks at nothing; turn its head")
        if v is None or not isinstance(v, Mapping):
            v = {"at": v}
        self._parts("gaze", v, ("at", "by", "head", "body", "blink"))
        head = v.get("head", .45)
        if isinstance(head, str) and head != "still":
            raise ValueError(f"gaze: how much of the way the head goes is a number, 0 to 1, or 'still', where it stays as it is, not {head!r}")
        if v.get("body") not in (None, "still"):
            raise ValueError(f"gaze: chest, hips and feet come round with a look as far as it asks for that, or stay as they are, 'still', not {v['body']!r}")
        at = v.get("at")
        if v.get("by") is not None:
            if at is None or isinstance(at, str):
                raise ValueError("gaze: `by` is how far beside a thing or a point of the scene it looks, so say what it looks `at`")
            at = Follows(at, tuple(float(x) for x in v["by"])) if hasattr(at, "get_center") else tuple(a + b for a, b in zip(at, v["by"], strict=True))
        return (None if at is None else self._seen(at), share := None if head == "still" else float(head), bool(v.get("blink", True)), None if v.get("body") else share)

    @staticmethod
    def _seen(at):
        """Something looked at. Eyes that stay on a face go from one eye of it to the other and to the mouth, and on a thing from place to place."""
        goal = Goal(at)
        if isinstance(goal.at, Follows) and hasattr(goal.at.of, "_stays"):
            goal.wide = _FACE_WIDE
        elif (half := goal.across()) is not None:
            goal.wide = min(max(half), 1.5 * _FACE_WIDE)
        return goal

    def _put(self, name, at, by, number) -> dict:
        """Something of the figure on a place. On a thing, and with nothing said of where, it is on that side of it that it comes from, and not in its
        middle."""
        goal = Goal(at, on=name)
        if isinstance(goal.at, str) and goal.at not in self.places:
            raise KeyError(f"{name!r} is put on {goal.at!r}, which is no place of this figure: {_near(goal.at, self.places)}")
        out = {(name, ("on", goal)): 1.0} | {(name, ("by", goal, i)): number(name, x) for i, x in enumerate(by or ())}
        if (half := goal.across()) is not None and any(half):
            out |= {(name, ("half", goal, i)): x if by is None or name == "hips" else 0.0 for i, x in enumerate(half)}
            if name == "hips":
                out[name, ("near", goal)] = float(by is None)
        return out

    def _limb(self, name, v, number):
        out = {}
        if isinstance(v, str):
            if name in self.hands and not self.fingers and v in HANDS and v != "relaxed":
                self._nothing(f"{name!r}: {v!r}")
            return self._drawing(name, v, number)
        v = {"at": None} if v is None else dict(v)
        if v.get("at", "") is None:  # it is let go: where it is when nothing is said of it (`Figure.on_goals`)
            v.pop("at"), v.pop("by", None)
            out[name, ("off",)] = 1.0
        if name not in self.hands:
            self._parts(name, v, ("at", "by", "gives", "holds", "hits", *(("with",) if "with" in v and not isinstance(v["with"], str) else ()), *(("aims",) if self.more.get(name) == "hand" else ()), *(("turn", "nod", "tilt") if self.more.get(name, True) else ()), *(("fingers", "palm") if self.more.get(name) == "hand" else ()), *(("bends",) if name in self.more else ())))
        if "bends" in v:
            out |= {(name, ("bends", i)): x for i, x in enumerate(_way(f"{name}: bends", v.pop("bends"), name.split(" ")[0]))}
        for k in ("fingers", "palm"):
            if k in v:
                out |= {(name, (k, i)): x for i, x in enumerate(_way(f"{name}: {k}", v.pop(k), name.split(" ")[0]))}
        for k, way in (("pushes", "forward"), ("pulls", "back")):
            if k in v and name in self.hands:
                out |= {(name, ("works", i)): x for i, x in enumerate(_force(f"{name}: {k}", v.pop(k), way, name.split(" ")[0]))}
        by = v.pop("by", None)
        if (part := v.pop("with", None)) is not None:
            if not isinstance(part, str):  # a place on what the hand has
                out[name, ("tip", tip := Goal(part))] = 1.0
                tip.lay = lay(tip.at)
            elif part not in GRIPS:
                raise ValueError(f"{name}: what is put there is one of {', '.join(GRIPS)}, or of what the hand has a place on that, a point of the scene where it is now or a part of it, not {part!r}")
            else:
                out |= {(name, ("with", k)): float(k == part) for k in GRIPS}
        if (way := v.pop("aims", None)) is not None:
            out |= {(name, ("aims", i)): x for i, x in enumerate(_way(f"{name}: aims", way, name.split(" ")[0]))}
        if "gives" in v:
            if "at" in v or not hasattr(to := v.pop("gives"), "get_center"):
                raise ValueError(f"{name}: `gives` is to whom it holds out what it has, a figure or a thing of the scene, and where that is follows from the two; to have it at a place of your own say `at` alone")
            out[name, ("gives", Follows(to), tuple(by or (0.0, 0.0, 0.0)))] = 1.0
        if "at" in v:
            out |= self._put(name, v.pop("at"), by, number)
        if "holds" in v:
            thing = v.pop("holds")
            if thing is not None and not hasattr(thing, "live"):
                raise ValueError(f"{name}: what it holds is a thing of the scene, or None for nothing any longer, not {thing!r}")
            out[name, ("holds", None if thing is None else Follows(Thing(thing).of))] = 1.0
        if (hard := v.pop("hits", None)):
            out[name, ("hits",)] = number(name, hard)
        for k in ("turn", "nod", "tilt"):
            if k in v:
                out[name, k] = number(name, v.pop(k))
        for k in CURLS:
            if k in v:
                if name in self.hands and not self.has_finger(k):
                    self._nothing(f"{name!r}: {k!r}")
                out[name, ("curl", k)] = number(name, v.pop(k))
        if name in self.hands and not self.fingers and (held := [k for k in v if k in HANDS and k != "relaxed"]):
            self._nothing(f"{name!r}: {held[0]!r}")
        return out | (self._drawing(name, v, number) if v else {})

    def _drawing(self, part, v, number) -> dict:
        """A hand that is told to hold something and to be relaxed too holds it as much as is said: easy is what is left of it."""
        if isinstance(v, Mapping) and self.drawings.get(part, ("",))[0] == "relaxed" in v and len(v) > 1:
            v = {k: x for k, x in v.items() if k != "relaxed"}
        return super()._drawing(part, v, number)

    @staticmethod
    def mirror(says: Mapping) -> dict:
        """What a pose says, on the other side: hands, feet, eyes and brows change sides, and so do places of the figure's own; what is in the middle turns
        the other way. A point or a thing of the scene stays where it is."""
        def other(n):
            for a, b in (SIDES, SIDES[::-1]):
                if n.startswith(a + " "):
                    return b + n[len(a):]
                if n.endswith(a.title()):
                    return n[:-len(a)] + b.title()
            return n

        out = {}
        for (name, what), v in says.items():
            back = what in ("turn", "tilt", "x")
            if isinstance(what, tuple):
                if what[0] == "number":
                    back, what = what[1] in ("mouthTurn", "look x"), ("number", other(what[1]))
                elif what[0] in ("on", "by", "half", "held", "against", "where", "face", "along"):
                    goal = Goal(other(what[1].at) if isinstance(what[1].at, str) else what[1].at)
                    goal.on = what[1].on and other(what[1].on)
                    what = what[0], goal, *(other(w) if isinstance(w, str) else w for w in what[2:])
                elif what[0] == "works" and len(what) > 2:
                    what = what[0], other(what[1]), what[2]
                back = back or what[0] in ("by", "fingers", "palm", "bends", "aims", "works") and what[-1] == 0
            out[other(name), what] = -v if back else v
        return out

    def value_at_rest(self, control):
        name, what = control
        if name == breath.BREATH:
            return breath.REST.get(what, 0.0)
        if isinstance(what, tuple) and what[0] in ("drawing", "number"):
            return super().value_at_rest(control)
        return 1.0 if isinstance(what, tuple) and what[0] == "scale" else 0.0

    def pose(self, says=None, figure=None, beside=None, /, **more):
        if beside is not None:
            raise TypeError(f"a pose is said as one thing; what goes beside it is for a stance that a figure is drawn in, and {says!r} is none")
        return Pose(self.told({**(says or {}), **more}, figure=figure), self, figure)


def look_anew(poses: Mapping[float, dict], start: Mapping) -> None:
    """`look` beside a gaze is the correction of that look: the next gaze forgets it. `poses`: what each says at its seconds, which this adds to."""
    for c in (("face", ("number", f"look {k}")) for k in "xy"):
        stands = start.get(c, 0.0)
        for t in sorted(poses):
            says = poses[t]
            if stands and ("gaze", "at") in says:
                says.setdefault(c, 0.0)
            stands = says.get(c, stands)


def face_of(values: Mapping, controls: SolidControls) -> dict:
    """The face controls that the features' shapes and a pose's own come to: numbers or arrays, by the names of `FACE`."""
    out = {}
    blink = values.get(("face", ("number", "blink")), 0.0)

    def add(name, v):
        out[name] = out[name] + v if name in out else v

    for (part, what), v in values.items():
        if part == "face" and what[0] == "number" and (what[1] in _FACE or what[1] in controls.words):
            add(what[1], v)
        elif part == "mouth" and what[0] == "says":  # what a line adds to it
            for name in (what[1] + "Left", what[1] + "Right") if what[1] in SIDED else (what[1],):
                add(name, v)
        elif part in ("mouth",) or part.split(" ")[-1] in ("eye", "brow"):
            side = part.split(" ")[0].title() if part != "mouth" else None
            for name, w in controls.shapes["mouth" if side is None else part.split(" ")[-1] + "s"][what[1]].items():
                if name.startswith("key:"):  # a shape key of the figure's own; what one says of lids a blink takes the place of
                    w = w * v * (1.0 if side is None else 1 - .92 * np.clip(blink, 0, 1) if part.endswith("eye") else 1.0)
                    if side and "*" in name:
                        add(name.replace("*", controls.key_sides[side.lower()]), w)
                    else:
                        add(name, w * (.5 if side else 1.0))
                elif name in SIDED:
                    for s in (side,) if side else ("Left", "Right"):
                        add(name + s, w * v)
                else:
                    add(name, w * v * (.5 if side and name in WHOLE else 1.0))
    for s in ("Left", "Right"):
        b = 1 - (1 - np.clip(out.get("eyeBlink" + s, 0.0), 0, 1.2)) * (1 - blink)
        out["eyeBlink" + s] = b
        for n in LIDS:
            if n + s in out:
                out[n + s] = out[n + s] * (1 - .92 * np.clip(blink, 0, 1))
    return out


_FACE = set(FACE)
_FEELS = (feels.FEELS, "hides", "swallows", "trembles")
__all__ = ["BROWS", "EYES", "FACE", "Goal", "HANDS", "MOUTHS", "SolidControls", "face_of", "look_anew"]
