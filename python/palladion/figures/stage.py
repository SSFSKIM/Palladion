"""A solid figure in a scene: `Figure`, whose controls are values that acts and lines move, its rig, told what they are at each moment, and the
meshes that the rig bends (`record.py`)."""

from __future__ import annotations

import contextlib
import copy
import functools
import hashlib
import itertools
import math
import os
import pickle
import warnings
import weakref
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import Group, Surface, Tracker, rigs
from palladion.core.nodes import P, ReadTarget
from palladion.expr import call_site, read
from palladion.ir.diagnostics import warn_at
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import is_view
from palladion.mobject.frame import frame_of, parts
from palladion.mobject.membership import owner_of, to_scene
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, point
from palladion.rig import breath, feels, holding, looks, people
from palladion.rig.holding import Hands
from palladion.expr import call_site
from palladion.rig.misses import LATER, SEEN, ReachWarning
from palladion.rig.pose import Pose, Way
from palladion.rig.posed import Posable
from palladion.rig.reads import NONE3, _script, as_it_begins, at_one_line, current_value, now, on_stage, once, write
from palladion.rig.spring import SETTLED, Spring, behind, over
from palladion.three_d.coloring import SpaceHandle, SurfaceHandle, surface_look
from palladion.three_d.images import ImagePaint
from palladion.timeline.stepped import Stepped

from . import arms, clear, drives, garments, grasp, laid, lamps, leaning, limbs, made, record, riding, skin, tears, usual
from . import turns as T
from .bones import Row
from .figure import HAPPENS, OVERLAP, STAYS_IN, WITHIN, Gazes, _frame, _rolled, breathing, calmed, darting, darts, happens, held_faces, not_wide, shifts, speaks, round_box, spoken, sways, turned, went
from .figure import Figure as Plain
from .hand_in_hand import Meets
from .words import HANDS, Follows, Goal, look_anew


#: From how far off what a part is to rest on that is said, in legs.
SHORT = .05
#: How far a hand has gone from a table, by its own lengths, as its fingers begin to close under what it took from there, and as they have.
CLEAR = (.08, .45)
#: How long they take for it at the least where there is time, in seconds: a hand that is a fist from one frame to the next has not moved.
GATHERS = .34
#: How much it counts what a hold costs an arm where the thing is taken or put down, against where it is used or carried: one bends a wrist for a moment, and doesn't work so.
TAKES = .5
#: How long a hand has at the least until its next pose, in seconds, for what it takes to go up in it (`grasp.comes_on`).
SETTLES = .5


def _kept(what: str, by: tuple, make, texts: tuple = ()):
    """What `make()` gives, kept between runs under all that it comes from: `by`, and this package's own text, or that of its modules that are named."""
    from palladion.results import _store

    store = _store(_kept)
    if store is None:
        return make()
    path = store.root / "figures" / f"{what}-{hashlib.sha256(repr((_text(texts), by)).encode()).hexdigest()[:40]}.pickle"
    try:
        return pickle.loads(path.read_bytes())
    except (OSError, pickle.UnpicklingError, EOFError):
        pass
    got = make()
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        beside = path.with_suffix(f".{os.getpid()}")
        beside.write_bytes(pickle.dumps(got, protocol=5))
        beside.replace(path)
    except OSError:  # a disk that is full keeps nothing
        pass
    return got


@functools.lru_cache(None)
def _text(names: tuple = ()) -> str:
    """The text that this package, the words' tables and the schema are, or some modules of the package."""
    here = Path(__file__).parent
    files = [here / "usual.json", *(here / f"{n}.py" for n in names)] if names else [*sorted(here.glob("*.py")), here / "usual.json", *(here.parent / "rig" / f"{n}.py" for n in ("face", "grips")), *sorted((here.parent / "ir").glob("schema_fb*"))]
    return hashlib.sha256(b"".join(f.read_bytes() for f in files if f.is_file())).hexdigest()


@functools.lru_cache(None)
def _skins(file, name, levels):
    """A mesh's skin and its faces, as bytes that every figure of this file shares."""
    def make():
        look = file.looks.get(file.skins.mesh(name).of, {})
        k = record.skin(file.skins, name, levels, look.get("low", (0, 0)), look.get("tiles", (1, 1)))
        sizes, corners, _ = file.skins.cage(name)
        start = np.cumsum(sizes) - sizes
        fan = np.concatenate([np.stack([start[sizes > i + 1], start[sizes > i + 1] + i, start[sizes > i + 1] + i + 1], 1) for i in range(1, int(sizes.max()) - 1)])
        rest = file.skins.points(name, file.rig({}, 1), "cage")[0]
        m = file.skins.mesh(name)
        if m.own:
            rest = record._moved(m.own[0], rest)
        slots = [int(s) for s in np.unique(m.slot)]
        return record.skin_bytes(k), [record.mesh_bytes(q) for q in k.mesh] if k.mesh else None, (rest.reshape(-1), corners[fan].reshape(-1).astype(np.uint32), np.zeros(0)), slots

    return _kept("skin", (file.key, name, levels), make)


_NONE = np.zeros(9), np.arange(3, dtype=np.uint32), np.zeros(0)


def _dressed(plain, name, says, meshes, all_=()):
    """A garment of a figure, kept between runs. `all_`: what is said of all that are worked out."""
    from palladion.three_d import cloth

    of = says.get("of", "cotton")
    fabric, spacing, what = of if isinstance(of, cloth.Fabric) else cloth.Fabric(of), says.get("spacing"), f"Figure's {name!r}"
    cloth.numbers_said(what, **{k: says[k] for k in ("inertia", "hem", "spacing") if k in says})
    where = {k: says[k] for k in ("mesh", "part") if k in says}
    beside = tuple(sorted(o["part"] for o in all_ if o is not says and "part" in o and "part" in says and o.get("mesh") == says.get("mesh")))
    by = (plain.file.key, name, where, beside, meshes, repr(fabric), spacing, cloth.spaced_for(1e6, fabric, spacing), *(Path(cloth.__file__).with_name(n).read_bytes() for n in ("even.py", "solid.py")))

    def make():
        try:
            return garments.dressed(plain, name, where, lambda area: cloth.spacing_for(what, area, fabric, spacing), meshes, beside)
        except garments.Unfit as why:
            return str(why)

    got = _kept("garment", by, make)
    if isinstance(got, str):  # it goes with its bones, as it would if nothing were said
        warn_at(garments.GarmentWarning(f"P.Figure({plain.name!r}, cloth={{{name!r}: ...}}): it isn't worked out as cloth and goes with the figure's bones: {got}."), *call_site())
        return None
    for n, (A, meta) in got.unseen.items():
        if n not in plain.file.skins.unseen:
            plain.file.skins.hide(n, A, meta)
    return got


def _cut_out(file, mesh, keep):
    """The bytes of a mesh without what is cloth of it, by all of its garments."""
    return _kept("cut", (file.key, mesh, hashlib.sha256(np.packbits(keep).tobytes()).hexdigest()), lambda: garments.cut_out(garments.skin_of(file, mesh), keep))


def _drawn_in(file, name, levels, by):
    """The bytes of a mesh's skin whose points lie elsewhere at rest."""
    def make():
        look = file.looks.get(file.skins.mesh(name).of, {})
        k = record.skin(file.skins, name, levels, look.get("low", (0, 0)), look.get("tiles", (1, 1)))
        k.rest = k.rest + by
        return record.skin_bytes(k)

    return _kept("drawn-in", (file.key, name, levels, hashlib.sha256(by.tobytes()).hexdigest()), make)


def _bends(node, by, rest):
    """A solid's own node, so that its handle goes on being that, as a surface that a rig bends."""
    node.__class__, node.bent, node.mesh, node.uvs = rigs.BentSurface, by, rest, np.zeros(2 * len(rest[0]) // 3)
    return _freed(node)


def _freed(node):
    """Out of what it was in, and where that had it."""
    node.uvs2 = node.tangents = None
    node.translation, node.rotation, node.angle, node.scale, node.skew = (0, 0, 0), (0, 0, 0, 1), 0, (1, 1, 1), (0, 0, 0)
    if node.parent is not None:
        node.parent.children.remove(node)
        node.parent = None
    return node


def _numbered_as(goal: Goal) -> Goal:
    out = Goal(_Numbered())
    out.point, out.own = goal.point, goal.own
    return out


class _Numbered:
    """What a goal's place is asked by, in a program that serves wherever the goal is."""

    def __call__(self, t):
        raise TypeError("a goal's place is told")


class _Looking:
    """How much of one of the things looked at there is through an act (`Gazes`), as `pose.Way` has a control's; and how far the lids are down by its
    looks and its blinks."""

    def __init__(self, gazes: Gazes, control, blinks, start: float):
        self.gazes, self.control, self.blinks, self.start = gazes, control, blinks, start
        looks_ = gazes.timed[1:]
        ends = [x for L in looks_ for x in (L.begins, L.ends)] + [x for b in blinks for x in (b - .075, b, b + .205)]
        self.times = np.unique([0.0, *(max(x, 1e-3) for x in ends)])
        on = control != _LIDS and control[1][0] in ("stays", "stayed")  # a head that goes on coming round after its look, under whatever comes then
        self.rests = float(self.times[-1]) + (STAYS_IN if on else 0.0)
        self.values = self(np.append(self.times, self.rests) if on else self.times)

    def __call__(self, t):
        if self.control == _LIDS:
            out = self.gazes.values(t)[_LIDS]
            for b in self.blinks:
                out = np.maximum(out, looks.blink(t, b))
            return out
        got = self.gazes.values(t).get(self.control)
        if got is None:  # what was looked at before, in part
            got = 0.0 * t + self.start
            for L in self.gazes.timed[1:2]:
                got = got * (1 - L.eyes(t))
        return got


_LIDS = ("gaze", "down")
LOOKS_OFF = .25  # how long after a hand sets out for its own ear with what is looked at the eyes are ahead again
LOOKS_AT_OTHERS = 8  # how many times a second it is looked where others are who act in the same play
_OTHERS: list = [None]  # the second of a play that all but one figure are asked about (`Figure._others_as_at`): that one, when its act is played, and the second of the play
_TEARS = ("face", ("number", "tearsLeft")), ("face", ("number", "tearsRight"))
#: The input by which a figure in clothes comes from its rest (`Plain.on_the_way`).
_REST = "from its rest"
#: How long two hands both hold a thing that goes from one to the other, in seconds from when the second is there.
BOTH_HOLD = .16
#: How far a hand goes down that takes over a thing as heavy as itself, in arms, in how many seconds and in how many it is back; and how much of that the other one goes up that is rid of it.
WEIGHS, IS_RID = (.07, .13, .42), .6
#: And how far one is shaken that has hold of a thing or lies on it as the other one hits as hard as it can within an arm's length of there.
SHAKEN = .013, .03, .15
#: How far round a tool is drawn back before it hits something, in radians.
WINDS = 1.2
#: And after the last blow, as it is lifted off what it hit; and as it springs back from that: a head goes up a little farther than the hand that has its handle.
LIFTED, SPRUNG = .8, .25
#: The texts that what is known of a hand and of how it has a thing comes from.
GRIPS = ("grasp", "usual", "arms", "skin", "turns", "words", "figure", "limbs", "card", "bones", "files")
#: Of two who look at each other before a camera: how far from it a face may look aside that is still seen, and how far past the other one it looks at most for that, in radians.
SEEN_BY = 58 * math.pi / 180, 21 * math.pi / 180
#: What it costs that the part of a thing that is left to who is given it is on the other side.
TO_WHOM = .6
#: What a part's twins are called (`Figure._part`).
_STILL = {False: "", "looks": ", but for looks", True: ", still", "built": ", as built"}


#: How rough the clear front of an eye is: a lamp shows there as a small sharp spot; at .12 sun lay over the whole iris as a pale veil.
CORNEA = .04
#: How much it greets by itself, of what `"greets": 1` does; and with what in its face it doesn't.
MEETS, GRIM = .6, {"sad", "angry", "low", "afraid", "suspicious", "in pain", "crying", "sulking", "disgusted", "worried", "sleepy", "surprised"}


class _Happens:
    """How far a part of it goes through an act with what startles it or with greeting somebody (`figure.happens`), as `pose.Way` has a control's."""

    def __init__(self, starts, control):
        self.starts, self.control = starts, control
        _, there, stays, back = HAPPENS[control[1][0]][control[1][1]]
        self.times = np.unique([0.0, *(max(at + x, 0.0) for at, _ in starts for x in (there, stays, back))])
        self.values = self(self.times)

    def __call__(self, t):
        return happens(self.control[1][0], self.starts, t)[self.control]


class _Sinks:
    """How far a hand goes up and down through an act for what weighs on it or shakes it: `[(at which second, how far, up above 0, in how many seconds it is there, and back), ...]`, over what is left of an act before."""

    def __init__(self, gives, left: float):
        self.gives, self.left = gives, left
        self.times = np.unique([0.0, WEIGHS[2], *(max(at + x, 0.0) for at, _, there, back in gives for x in (0.0, there, there + back))])
        self.values = self(self.times)

    def __call__(self, t):
        ease = lambda u: (u := np.minimum(np.maximum(u, 0.0), 1.0)) * u * (3.0 - 2.0 * u)  # noqa: E731
        return self.left * (1.0 - ease(t / WEIGHS[2])) + sum((far * (ease((t - at) / there) - ease((t - at - there) / back)) for at, far, there, back in self.gives), 0.0 * t)


class _Me:
    """A figure, for what else stands for it."""

    def __init__(self, of):
        self.of = weakref.ref(of)

    def __deepcopy__(self, memo):
        return self


class Figure(Hands, Posable, SpaceHandle):
    """A solid figure that acts: `girl = P.Figure("rain")`, by its file's name or folder. Poses speak of it in the drawn figures' words, and it goes
    through them by `P.Act`:

        self.play(P.Act(girl, {0: {"gaze": cup}, 1.6: {"brows": {"sad": .6}}, (2.5, 3.4): {"right hand": {"at": cup, "with": "fingers"}, "mouth": {"smile": .8}}}))

    A pose's moment is when it has arrived; until it has to set out a thing stands still. Hands, feet and looks go to a point, to a thing of the
    scene, which they stay on wherever that goes, or to a place of the figure's own ("chin"). `blinks=(2.5, 6.4)`: when it blinks beside those of its own.

    `alive`: breath, blinks and the small unrest of eyes, head and body, a value of its own: `girl.alive.animate.set_value(0)` for a statue. `blinking`:
    of these the blinks, 0 where all of them are to be yours. `eye_light`: how
    bright the spot of light in its eyes is, 1 as the scene's lamps have it, 0 for eyes without, a value too. `girl["head"]`
    goes with a part of it, and so does what is added to that: `girl["right hand"].add(cup)`. `levels`: how often its faces are divided, else as its
    maker has it. `girl.sheet(path=...)` draws every word it knows, `girl.act(poses).strip(path=...)` an act before it is played."""

    in_world = True  # and no flat drawing, though most of its nodes draw nothing (`three_d.camera`)
    _BY_WHO_HAS = (*Hands._BY_WHO_HAS, "gives")
    _ACTS = {"overlap": OVERLAP, "push": 0.0, "within": WITHIN, "blinks": ()}
    _KEPT = (*Posable._KEPT, "alive", "blinking", "eye_light", "_parts", "_drives", "_swings", "_lines", "_tracks", "_steps", "_looking", "_clock")

    def __init__(self, name: str, *, alive: float = 1.0, blinking: float = 1.0, eye_light: float = 1.0, levels: int | None = None, loose=None, cloth=None, key: str | None = None):
        F = self.plain = name if isinstance(name, Plain) else Plain(name)
        self._speaks(F._controls)
        self._parts: dict[str, Part] = {}
        self._drives = {}
        self._on = {}  # what follows on springs what it is on, a seat, or what else carries it, by that (`_ridden`)
        self._carried = False  # whether the script moves it otherwise than by its walks
        self._joined = {}  # what its limbs have together with another's, by the limb, that one and its limb (`hand_in_hand`)
        self._off = ()  # what its hands go round (`keep_off`)
        self._stood = {}  # how it stands as its controls are told so, while an act is being worked out (`_Ahead`)
        self._when = self._then = None  # when the act that is being worked out is played, and where the figure stands at the second that is asked for (`_as_at`)
        self._out_to = {}
        self._taken_at = {}  # where the act that is being worked out takes things (`_through_hands`)
        self._poses, self._all_takes = {}, []  # and what its poses say and its hands take (`_brought`)
        self._goes_up = {}  # of the fingers of a hand that came on a thing from above (`grasp.comes_on`), how they are then, how they have it, and how far that goes in the hand between: by the hand and its joints in either
        self._in_air = {}  # of the fingers of a hand that has a thing as it lies on something, how they are in the air (`_clears`): by the hand and its joints there
        self.rig = rigs.Rig(b"", {}, (), key="rig")
        node = Group(self.rig, key=key, type_name="Figure")
        self.meshes = [n for n in F.file.skins.meshes if n not in F.card.hidden and n not in F.file.apart]
        self._drawn, worn, under = [], getattr(F.file, "worn", {}), _under_clear(F.file, F.card.clear, self.meshes)
        says = garments.said_of(cloth, F.card, self.meshes, F.name)
        self._clothes = {n: _dressed(F, n, of, self.meshes, says.values()) for n, of in says.items()}
        self._clothes = {n: w for n, w in self._clothes.items() if w is not None}
        unseen, self.meshes = len(self.meshes), [*self.meshes, *dict.fromkeys(n for w in self._clothes.values() for n in (w.guide[0], *(m for m, *_ in w.meets), *([w.fills] if w.fills else ())) if n not in self.meshes)]

        def bent(name, triangles, levels):
            """A surface of its own that is not seen."""
            skin, own, rest, _ = _skins(F.file, name, levels)
            s = rigs.BentSurface(rigs.Bent(self.rig, self.meshes.index(name), skin, triangles or (own[0] if own else None), 0), mesh=rest, uvs=np.zeros(2 * len(rest[0]) // 3), type_name="Mesh")
            s.visible = False
            node.add(s)
            return s

        cut = {}
        for w in self._clothes.values():
            if w.mesh in worn:
                s = _freed(worn[w.mesh])
            else:
                s = Surface(mesh=_NONE, uvs=np.zeros(6), key=w.mesh if w.keep is None else w.name, type_name="Mesh")
            garments.put_on(s, w, bent, says[w.name], [t.node for of in getattr(F.file, "parts", {}).values() for t in of if _has_skin(t.node)])
            if w.mesh not in worn:
                _look(F.file, s, w.mesh, int(F.file.skins.meshes[w.mesh].slot.max(initial=0)), w.mesh in F.card.clear, F.card.inside)
            s.double_sided = True
            cut[w.mesh] = w.keep if cut.get(w.mesh) is None else cut[w.mesh] & w.keep
            self._drawn.append(s)
            node.add(s)
            if w.fills:
                legs = bent(w.fills, None, 0)
                _look(F.file, legs, w.mesh, int(F.file.skins.meshes[w.mesh].slot.max(initial=0)), False, F.card.inside)
                legs.visible, legs.double_sided = True, True
                self._drawn.append(legs)
        for part, mesh in enumerate(self.meshes[:unseen]):
            if mesh in cut and cut[mesh] is None:
                continue
            skin, own, rest, slots = _skins(F.file, mesh, levels)
            if mesh in cut:
                own = [_cut_out(F.file, mesh, cut[mesh])]
                if by := [w.drawn_in for w in self._clothes.values() if w.mesh == mesh and w.drawn_in is not None]:
                    most = np.argmax([np.linalg.norm(b, axis=1) for b in by], 0)
                    skin = _drawn_in(F.file, mesh, levels, np.stack(by)[most, np.arange(len(most))])
            if mesh in worn:  # a solid of the script's, which is bent from now on
                node.add(_bends(worn[mesh], rigs.Bent(self.rig, part, skin, own[0], 0), rest))
                self._drawn.append(worn[mesh])
                continue
            for i, slot in enumerate(slots):
                s = rigs.BentSurface(rigs.Bent(self.rig, part, skin, own[i] if own else None, 0 if own else i), mesh=rest, uvs=np.zeros(2 * len(rest[0]) // 3), key=f"{mesh}/{slot}" if len(slots) > 1 else mesh, type_name="Mesh")
                if len(slots) > 1:
                    s._skin_slot = slot  # a selector of the skin; node keys do not survive a copy
                _look(F.file, s, mesh, slot, mesh in F.card.clear, F.card.inside)
                if mesh in under:
                    s.specular = 0.0
                self._drawn.append(s)
                node.add(s)
        super().__init__(node)
        node._acts = weakref.ref(self)
        self.rig._figure = weakref.ref(self)
        self._me = _Me(self)  # one for the figure and what stands for it in the script's own account of the film
        holding._FIGURES.add(self)
        self.alive = self._own(ValueTracker(float(alive)))
        self.blinking = self._own(ValueTracker(float(blinking)))
        self.eye_light = self._own(ValueTracker(float(eye_light)))
        self._lines = {}  # what spoken lines have of it, by whether it hears them, the track and the channel's name (`rig.speech`)
        self._looking: list = []  # the last acts of it that the script has come to, for what they are still about as the next begins
        self._tracks = {False: 0, True: 0}  # how many lines it says and hears
        self._clock = None  # of its breath, once that is told to go faster or slower
        self._met = {}  # whom its eyes have come to, by the acts in which they do (`holding.When`)
        self._steps, self._walks = {}, []  # what its walks say of its body, by its name, and they (`walking.py`)
        self.loose = {n: how for n, (_, _, how) in F.swinging.items()} | self._springs(loose)
        self._swings = {(n, i, k): self._own(ValueTracker(0.0)) for n, how in self.loose.items() if how is not None for i in range(F.swinging[n][0]) for k in range(4)}
        if any(v and self._has_tears(c) for c, v in F.stands.items()):
            self._weeps()
        for bone, things in getattr(F.file, "parts", {}).items():
            self._part(bone, still="built").add(*things)
        if "glint" in F.card.eyes:  # at hand when the scene is compiled
            for part in ("head", *(F.card.side(F.card.eyes["glint"][0], s) for s in ("left", "right"))):
                self._part(part)

    @classmethod
    def made(cls, name: str, bones: dict, *, parts: dict | None = None, skins=(), alive: float = 1.0, blinking: float = 1.0, eye_light: float = 1.0, loose=None, cloth=None, key: str | None = None, **card) -> Figure:
        """A figure that the script builds, a machine, a creature, a puppet:

            crane = P.Figure.made("crane",
                bones={"base": (0, 0, 0), "boom": ("base", (0, -.05, .5)), "stick": ("boom", (0, -.6, .9)), "hook": ("stick", (0, -1.0, .5))},
                parts={"base": P.Box(.6, .6, .5).shift((0, 0, .25)), "boom": P.Line3D((0, -.05, .5), (0, -.6, .9), .05), "stick": ..., "hook": ...},
                limbs={"hook": {"bones": ("boom", "stick", "hook")}}, own={"swing": ["base turn.z 1"]})

        All is written where it is as the figure stands at rest, in metres: it faces -y, its left is x, z is up. `bones`: where each begins, and what it hangs from; a third
        entry gives it axes of its own, three columns, for a hinge that lies aslant. `parts`: what goes with each bone, any solid, light, words or group, or a
        list of them. They stay yours: a part has its material, glows, is animated, as anything of the scene. `skins`: what bends, each a `P.Skin`. The rest are the tables of a
        card by their names, `body`, `eyes`, `limbs`, `places`, `own`, `hangs`, `breath`, `stands`, `face`, `shapes`, `expressions`, and none of them is needed."""
        return cls(Plain(made.Made(name, bones, parts, skins, **card)), alive=alive, blinking=blinking, eye_light=eye_light, loose=loose, cloth=cloth, key=key)

    def _springs(self, loose) -> dict:
        """What a script says of what hangs from it."""
        hangs = self.plain.swinging
        if loose is None or loose is False:
            return {} if loose is None else dict.fromkeys(hangs)
        if isinstance(loose, Spring):
            loose = dict.fromkeys(self.plain.card.hangs, loose)
        if not isinstance(loose, dict):
            raise TypeError(f"loose: a P.Spring for each of what hangs, {{'ponytail': P.Spring(1.2, .2)}}, one P.Spring for all, or False to hold it still, not {loose!r}")
        for n, how in loose.items():
            if n not in hangs:
                if n not in self.plain.card.lacks:
                    raise KeyError(f"loose: {n!r} is nothing that hangs from {self.plain.name!r}: {', '.join(hangs) or 'nothing does'}")
                self.plain._controls._nothing(f"loose={{{n!r}: ...}}")
            if not isinstance(how, Spring | None):
                raise TypeError(f"loose: {n!r} hangs on a P.Spring(frequency, damping_ratio), or on None to go with what it is on, not {how!r}")
            if how is not None and how != Spring(**{k: getattr(how, k) for k in ("frequency", "damping_ratio", "limit", "slower", "inertia")}):
                raise NotImplementedError(f"loose: of a P.Spring what hangs from a solid figure has frequency, damping_ratio, limit, slower and inertia; not yet the rest of {how!r}")
        return {n: how for n, how in loose.items() if n in hangs}

    def _glinting(self) -> bool:
        """Whether its eyes have a light of their own (`glints.py`)."""
        return "glint" in self.plain.card.eyes and (_moves(self.eye_light) or fold(self.eye_light.node.base("value")[0]) != 0)

    def __repr__(self) -> str:
        return f"<P.Figure {self.plain.name!r}>"

    # -- pictures while a script is written ----------------------------------------------
    def sheet(self, says=None, *args, **how):
        """A page of its face in each word it knows, or in those of `says` (`figures.Figure.sheet`), what they look at and reach for where it is at this line."""
        if says is not None:
            says, (A, b), it = {n: self.pose(p) for n, p in says.items()}, self._stands_at(), self._controls

            def here(p):
                """A pose whose goals in the scene are places of the figure's own."""
                look = p.get(("gaze", "at"))
                goals = [g for g in dict.fromkeys([*(look[:1] if look else ()), *_goals(p)]) if g is not None and not isinstance(g.at, str)]
                over = {g: Goal(tuple(np.linalg.solve(A, np.asarray(self._goal_now(g, {}), float) - b))) for g in goals}
                for g, o in over.items():
                    o.point = g.point
                out = {_with(w, over): (over.get(v[0], v[0]), *v[1:]) if w == ("gaze", "at") else v for w, v in p.items()}
                for n, w in {(n, w[:2]): None for n, w in out if isinstance(w, tuple) and w[0] == "half"}:
                    out |= {(n, (*w, i)): x for i, x in enumerate(_along(A.T, [out.get((n, (*w, i)), 0.0) for i in range(3)]))}
                return Pose(out, it)
            says = {n: here(p) for n, p in says.items()}
        return self.plain.sheet(says, *args, **how)

    def act(self, poses, **how):
        """The act by itself, for pictures of it: `girl.act(poses).strip(4, 7, .125, path="strip.png")`. `P.Act(girl, poses)` plays it. What poses name
        of the scene is where it is at this line of the script."""
        here = copy.copy(self.plain)
        here._standing(*self._stands_at())
        here.keeps_off = self._kept_off()
        poses = {at: p if isinstance(p, Pose) else self.pose(p) for at, p in poses.items()}
        if any(isinstance(c[1], tuple) and c[1][0] == "against" for p in poses.values() for c in p):
            plain, start = {float(at[1] if isinstance(at, tuple) else at): dict(p) for at, p in poses.items()}, self._starts([])
            flat = self._rests(plain, start, lambda keys: self.plain.ways(keys, start), alone=True)
            poses = {at: Pose({c: v for c, v in plain[float(at[1] if isinstance(at, tuple) else at)].items() if c not in flat}, p.of) for at, p in poses.items()}
            here.stands = Pose({**here.stands._says, **{c: float(w.values[0]) for c, w in flat.items()}}, here.stands.of)
        here.greets_whom = lambda says, seen, starts: self._greets(says, seen, starts, self._starts([]), None)  # as the film has it
        for value in ("alive", "blinking"):
            how.setdefault(value, float(now([current_value(getattr(self, value))], f"{value} of a figure")[0]))
        return here.act(poses, **how)

    def words(self) -> str:
        """What poses may say of it: `print(girl.words())`."""
        return self.plain.words()

    # -- what is in its way ------------------------------------------------------------------
    def keep_off(self, *things) -> Figure:
        """Its hands go round these things, over the nearest edge, instead of through them: `girl.keep_off(table)`. Each is taken for the box about it, in its own ways, as it
        stands at the line of an act. It holds for the acts after this line, and `girl.keep_off()` ends it. What stands about it its arms go round by themselves as well as they can (`clear`);
        `girl.keep_off(None)` has them go through all, a ghost's."""
        if things == (None,):
            self._itself._off = None
            return self
        for thing in things:
            if not hasattr(thing, "get_zenith"):
                raise TypeError(f"keep_off: a thing of the scene, a table or a shelf, not {thing!r}")
        self._itself._off = things
        return self

    def _kept_off(self, takes=()) -> list:
        """The boxes about the things that its hands go round: the middle, the box's own ways and half its size, in the scene. Those it was told, and what it
        `takes` a thing from, a table, a shelf, if that is larger than a hand and neither the thing nor the figure is in it, as they would be in a room."""
        out = []
        if self._itself._off is None:
            return out
        for thing in self._itself._off:
            half, tris = Goal(thing).across(), None if thing.node is None else skin.of(thing)
            if half is None:
                raise ValueError(f"keep_off: how large {thing!r} is isn't known at this line")
            if tris is None:
                out.append((np.asarray(goal_now(Goal(thing)), float), np.eye(3), np.asarray(half)))
                continue
            turn = _own_ways(thing)
            p = tris.reshape(-1, 3) @ turn
            low, high = p.min(0), p.max(0)
            out.append((turn @ ((low + high) / 2), turn, (high - low) / 2))
        told = {id(m) for thing in self._itself._off for m in thing.get_family()}
        for thing in takes:
            if (its := holding.held(thing)) is not None and its.hands and its.who_now() or (half := Goal(thing).across()) is None or not any(half):
                continue
            at, half = np.asarray(goal_now(Goal(thing)), float), np.asarray(half, float)
            A, b = self._stands_at()
            long = max((np.linalg.norm(A[:, 0]) * np.linalg.norm(h.knuckles - h.wrist) for hand in self._controls.hands if (h := self.plain.hand(hand.split(" ")[0])) is not None), default=np.inf)
            body = A @ np.asarray(self.plain.rig.bones[next(iter(self.plain.rig.bones))]["rest"], float)[:3, 3] + b
            for m, tris in self._others(thing):
                low, high = tris.reshape(-1, 3).min(0), tris.reshape(-1, 3).max(0)
                inside = [((low < p) & (p < high)).all() for p in (at, body)]
                if id(m) not in told and not any(inside) and np.sort(high - low)[1] > 2 * long and (np.abs(np.clip(at, low, high) - at) < half + .3 * long).all():
                    out.append(((low + high) / 2, np.eye(3), (high - low) / 2))
        return out

    # -- light on it -----------------------------------------------------------------------
    def lamp(self, view, illuminance: float = 5.0, *, side: float = lamps.SIDE, above: float = lamps.ABOVE, away: float | None = None, size=None, color="#ffe3c4",
             looks_at=None, of: str = "head", casts_shadows: bool = True):
        """A lamp placed from where its face looks, for the scene: `scene.add(girl.lamp(scene.camera))`. It stands `side`, 45 degrees, to that side of the
        face's front on which `view` is, and `above` it, 35 degrees, in radians both, and gives the face `illuminance` lux. `view` is the camera, a
        place or a thing, a window that the light is to come from, or "left" or "right", its own. `side=-45*P.DEGREES` is the side away from the
        camera, `side=150*P.DEGREES` a light from behind.

        The face's front is the one that it has at this line of the script, or would have as it `looks_at` a place or a thing. There the lamp stays: it
        is a light like any other, and goes with nothing. `away` is how far it is, as far as the figure is tall unless stated, and `size` its
        width and height, or one number for both: larger is softer. `of`: another part of it whose front counts."""
        return lamps.lamp(self._itself, view, illuminance, side, above, away, size, color, looks_at, of, casts_shadows)

    def eye_to_eye(self, other, view, head: float = .7) -> dict:
        """What a `gaze` says of one that looks into another's eyes so that `view`, a camera or a place, sees both faces: `{.5: {"gaze": girl.eye_to_eye(boy, view)}}`, and the same of him to her. As actors do before a camera, each looks a little past the
        other on our side, as far as a face needs to be seen, `SEEN_BY`, and no farther than one still takes it for a look at the other. `other`: a figure, or one of its parts."""
        to = other["head"] if isinstance(other, Figure) else other
        at = [np.asarray(goal_now(Goal(v)), float) for v in (self["head"], to, view)]
        along, seen = ((v - at[0])[:2] for v in at[1:])
        far = float(np.linalg.norm(along))
        if far < 1e-6 or not np.linalg.norm(seen) > 1e-6:
            return {"at": to, "head": head}
        off = math.atan2(float(along[0] * seen[1] - along[1] * seen[0]), float(along @ seen))
        turn = math.copysign(min(max(abs(off) - SEEN_BY[0], 0.0), SEEN_BY[1]), off)
        by = np.array([[math.cos(turn) - 1, -math.sin(turn)], [math.sin(turn), math.cos(turn) - 1]]) @ along
        return {"at": to, "by": (round(float(by[0]), 4), round(float(by[1]), 4), 0.0), "head": head}

    # -- where it is -----------------------------------------------------------------------
    def _points(self):
        return self.plain.points

    def _placed_members(self) -> list:
        return [*super()._placed_members(), *self.__dict__.get("_parts", {}).values()]

    def _held_with(self) -> list:
        # A drawing can keep the performance live without the figure being on stage.
        return [*super()._held_with(), *self._drives.values()]

    def _copied_late(self, new: Figure, memo: dict) -> None:
        # The shadow owns a rig node, but the part expressions still name the original's.
        # Make both names designate the same rig when the copy's reads are rebound.
        memo[id(self.rig)] = new.rig
        super()._copied_late(new, memo)
        # Parts are declared in rig order. Those added since the shadow was taken
        # were copied with the handles above, not with the shadow's node tree.
        for part in new._parts.values():
            if part.node.parent is None:
                new.node.add(part.node)
        if tears.NAME in self.meshes and not any(c.key == tears.NAME for c in new.node.children):  # and so the skin of its tears
            new.meshes, new._drawn = [n for n in self.meshes if n != tears.NAME], list(new._drawn)
            new._weeps()

    def _copied(self) -> None:
        super()._copied()
        self.node._acts = weakref.ref(self)
        self._met = {}
        self._walks = []  # those that are made and not played are the original's
        self._joined = {}
        self.rig._figure = weakref.ref(self)
        if not SHADOW[0]:
            self._me = _Me(self)
            # What is in its hands is one thing, and the original's.
            self._said = {c: v for c, v in self._said.items() if c[0] != "holds"}
            holding._FIGURES.add(self)
        for drive in self._drives.values():
            drive.node.figure = self
        for p in self._parts.values():
            p._parents[id(self)] = weakref.ref(self)
        self._unsettled = True

    def mesh(self, name: str) -> SurfaceHandle:
        """The drawn surface of one skin, for example `actor.mesh("face").material = ink` before the first play.

        Use a name from `actor.meshes`; where several materials divide it, name one draw as "mesh/slot".
        This is the surface itself, not a copy or another object to add to the scene.
        """
        actor = self._itself
        draws = [s for s in actor.node.children if isinstance(s, rigs.BentSurface) and s.bent.rig is actor.rig]
        parts = [s for s in draws if actor.meshes[s.bent.part] == name]
        if len(parts) == 1:
            return SurfaceHandle(parts[0])
        slots = {f"{actor.meshes[s.bent.part]}/{s._skin_slot}": s for s in parts or draws if hasattr(s, "_skin_slot")}
        if not parts and name in slots:
            return SurfaceHandle(slots[name])
        choices = list(slots) if parts else actor.meshes
        raise KeyError(f"Figure.mesh({name!r}): choose one of {', '.join(choices) or 'no meshes'}")

    def __getitem__(self, name) -> Part:
        """What goes with a part of it: a place of its own, a word of its body ("head", "right hand"), or a bone by its rig's name. What is added to
        it lies there in the figure's own directions as it stands: x to its left, -y forward, z up."""
        if not isinstance(name, str):
            return super().__getitem__(name)
        return self._itself._part(name)

    def mesh(self, name: str) -> SurfaceHandle:
        """The drawn surface of one skin, for example `actor.mesh("face").material = ink` before the first play.

        Use a name from `actor.meshes`; where several materials divide it, name one draw as "mesh/slot".
        This is the surface itself, not a copy or another object to add to the scene.
        """
        actor = self._itself
        draws = [s for s in actor.node.children if isinstance(s, rigs.BentSurface) and s.bent.rig is actor.rig]
        parts = [s for s in draws if actor.meshes[s.bent.part] == name]
        if len(parts) == 1:
            return SurfaceHandle(parts[0])
        slots = {f"{actor.meshes[s.bent.part]}/{s._skin_slot}": s for s in parts or draws if hasattr(s, "_skin_slot")}
        if not parts and name in slots:
            return SurfaceHandle(slots[name])
        choices = list(slots) if parts else actor.meshes
        raise KeyError(f"Figure.mesh({name!r}): choose one of {', '.join(choices) or 'no meshes'}")

    def control(self, name: str, shape: str | None = None) -> X.Expr:
        """A live number for a drawing: `actor.control("blink")`, `actor.control("left eye", "narrow")`,
        `crane.control("swing")`. Read a named scalar or one part's shape weight, even before playing an act.

        This is the drive, not the final deformation. Blink includes closure from a gaze change; read
        "eyeBlinkLeft" separately for an individual wink. For the solved pose use `P.frame_of(actor["head"])`.
        """
        return drives.control(self._itself, name, shape)

    def _looked_at(self) -> Part:
        """What of it others look at, and reach for, who are told to with nothing more said."""
        body = self.plain.card.body
        return self._itself._part("head" if "head" in body else "hips" if "hips" in body else next(iter(self.plain.rig.bones)))

    def _seen_middle(self) -> tuple:
        """The middle of it as it stands, at every moment, for a camera that has all of it in its picture: over its hips, and steadier than what it does for hands and looks. It is no
        box of what is drawn, for the light in its eyes lies where that very camera sees it."""
        F, it = self.plain, self._itself
        node, p = it.node, sum(F.size) / 2
        if "hips" in F.card.body:
            bone, own = it._goes_with("hips")
            node, p = it._part("hips", still=True).node, (0.0, 0.0, p[2] - (np.asarray(F.rig.bones[bone]["rest"], float) @ own[0])[2, 3])
        return tuple(node.read_world(12 + i) + sum(float(p[k]) * node.read_world(4 * k + i) for k in range(3) if p[k]) for i in range(3))

    def _part(self, name: str, still: bool | str = False) -> Part:
        """`still`: where the part is but for what its body does of itself for hands and looks, for two who look at each other; "looks": but for
        what it does for looks alone. "built": a bone's own frame that lies, at rest, where the figure's does, for what is written in its places."""
        it, called = self, name + _STILL[still]
        got = it._parts.get(called)
        if got is None:
            it._frame(name, still)
            at = it._reads(len(it._parts))
            node = Group(key="at " + called)
            node.translation, node.rotation, node.scale = tuple(at[:3]), (at[4], at[5], at[6], at[3]), tuple(at[7:10])
            it.node.add(node)
            got = it._parts[called] = Part(node, name, still)
            got._parents[id(it)] = weakref.ref(it)
            it._unsettled = True
        return got

    def _reads(self, part: int) -> list:
        """What the rig says of a part, by its number: its place, turn (w first), size and how far it leans (`record.Recording`)."""
        return [read(ReadTarget(self.rig, "rig_number", P.Translation, 13 * part + i, False)) for i in range(13)]

    def _frame(self, name: str, still) -> tuple:
        """The bone that a part goes with, and from it to the part's own frame."""
        return (name, self.plain.rig.bones[name]["back"][None]) if still == "built" else self._goes_with(name)

    def _goes_with(self, name: str) -> tuple:
        """The bone that a part's name means, and from it to a frame that stands there as the figure does at rest."""
        B, M = self.plain.rig.bones, np.eye(4)
        bone, M[:3, 3] = self.plain.goes_with(name)
        return bone, (np.linalg.inv(B[bone]["rest"]) @ M if bone else M)[None]  # a foothold stays where it is

    # -- what poses say of it ----------------------------------------------------------------
    @property
    def rest(self) -> Pose:
        """As it stands before anything is said of it."""
        return Pose({**self._controls.rest, **self.plain.stands}, self._controls, self._itself)

    def _at_rest(self, control) -> float:
        return self.plain.stands.get(control, super()._at_rest(control))

    def _has(self, control) -> bool:
        """The first shape of a feature has what the others leave."""
        name, what = control
        return not (isinstance(what, tuple) and what[0] == "drawing" and what[1] == self._controls.drawings[name][0])

    def _whole_pose(self, says: dict) -> dict:
        for n, shapes in self._controls.drawings.items():
            if any((n, ("drawing", d)) in says for d in shapes[1:]):
                says[n, ("drawing", shapes[0])] = 1.0 - sum(says.get((n, ("drawing", d)), 0.0) for d in shapes[1:])
        return says

    def _followed(self, via) -> str:
        return "a pose's goals go on being on a thing wherever it goes, `{\"gaze\": dot}`, `{\"right hand\": {\"at\": dot}}`, or a pose is played by `P.Act`"

    def _placed_whole(self, pose: Pose):
        with at_one_line():
            return self._placed_there(pose)

    def _placed_there(self, pose: Pose):
        """With what follows for goals it doesn't name: a hand is on one thing, and so are the eyes."""
        said = self._all_said()
        plain, takes = self._takes_apart({0.0: pose})
        self._goes_with_seats(plain)
        self._holds_out(plain, takes, said, None)
        self._uses(plain, takes)
        self._late_now = self._late()
        steps, self._refits, self._closed, self._taken_at, self._when, self._shared, self._elbows, self._from_above, self._sits = {}, {}, {}, {}, None, {}, set(), {}, {}
        if any(c[0] in self._controls.hands or c[0] in self.plain.chains for c in plain[0.0]):
            start = self._starts([Pose(plain[0.0], self._controls)])
            takes = self._together(plain, takes, start, None)
            self._fits(plain, takes, start, lambda keys: self.plain.ways(keys, start), self._late())
        if takes or self._in_hands(said):
            start = self._starts([Pose(plain[0.0], self._controls)])
            steps = self._through_hands(plain, takes, start, lambda keys: self.plain.ways(keys, start), self._late())
            self._clears(plain, takes, start, lambda keys: self.plain.ways(keys, start), self._late())
        self._all_used()
        self._elbows_home(plain, self._starts([]))
        plain = {0.0: dict(plain[0.0])}
        self._rests(plain, (start := self._starts([])), lambda keys: self.plain.ways(keys, start))
        says = plain[0.0]
        look, *_ = (says.pop(("gaze", k), None) for k in ("at", *HAPPENS))
        if feels.says_any(says):
            says = {**{c: 0.0 for c in said if c[0] == feels.FELT}, **feels.stood(says, self._controls.face_says)}
        says = feels.over(says, self._starts([])._says) if any(c[0] == feels.FELT for c in said) else says
        keys = {0.0: Pose(says, self._controls)}
        has = {h for h in self._in_hands(said)} - {h for _, h, of in takes if of is None} | {h for _, h, of in takes if of is not None}
        self.plain.on_goals(keys, Pose({**self.plain.stands, **dict.fromkeys(said, 0.0)}, self._controls), lambda hand, t: hand in has)
        says = dict(keys[0.0]._says)
        if look is not None:
            goal, share, _, body = look
            stay = {*(("head", "round", "stays") if share is None else ()), *(("body", "stayed") if body is None else ())}
            says |= {c: 0.0 for c in said if c[0] == "gaze" and isinstance(c[1], tuple) and c[1][0] not in stay}
            if goal is not None:
                says |= {("gaze", ("eyes", goal)): 1.0} | {("gaze", (part, goal, much)): 1.0 for part, much in (("head", share), ("body", body)) if much is not None}
                before = self._starts([])._says
                values, over = self._numbered({c: v for c, v in {**before, **says}.items() if c[0] not in ("gaze", "holds")}, [goal])
                was = self._looks_round(before)
                side, = Gazes([(0.0, (over.get(goal, goal), share, False, body))], {over.get(goal, goal): was.get(goal, (0.0, False))}).measured(self.plain, values).sides
                if side:
                    says["gaze", ("round", goal)] = side
        return Pose(says | {c: w.values[-1] for c, w in steps.items()}, self._controls, self._itself)

    # -- a line that it says or hears (`rig.speech`) --------------------------------------------
    def _spoken(self, line, **how):
        """What a voice's line has of it."""
        return spoken(self.plain, line, **how)

    def _track(self, hears: bool, names) -> list:
        """The values of a line's channels, one for each name. A line comes to rest a little after its last sound, when the next may have begun: three
        tracks by turns keep them apart."""
        it = self._itself
        track = it._tracks[hears] % 3
        it._tracks[hears] += bool(names)
        for n in names:
            if (hears, track, n) not in it._lines:
                got = it._lines[hears, track, n] = it._own(ValueTracker(0.0))
                got.node._called = repr(it), f"what it {'hears' if hears else 'says'}: {n}"
                it._unsettled = True
        return [it._lines[hears, track, n] for n in names]

    # -- its walks (`walking.py`) -----------------------------------------------------------------
    def _walk(self, *args, **how):
        from .walking import Walk

        return Walk(self, *args, **how)

    def _breath_goes(self, t):
        """The seconds of its breath: those of the scene, until a pose has it breathe faster or slower."""
        if self._clock is None or breath.RATE not in self._said:
            return t
        clock, rate = self._clock.node, self._said[breath.RATE].node
        write(clock, "value", (0.0, 0.0))
        clock._stepped = Stepped(lambda dt: [(clock, lambda s: (s.value[0] + dt * rate.read("value", 0), 0.0))])
        return clock.read("value", 0)

    def _value(self, control) -> ValueTracker:
        it = self._itself
        if control == breath.RATE and it._clock is None:
            it._clock = it._own(ValueTracker(0.0))
            it._clock.node._called = repr(it), "the seconds of its breath"
        if tears.NAME not in it.meshes and self._has_tears(control):
            it._weeps()
        return super()._value(control)

    def _has_tears(self, control) -> bool:
        """Whether a control is of its tears, or a shape of a feature in which there are some."""
        name, what = control
        part = name.split(" ")[-1]
        says = self._controls.shapes.get(part if part == "mouth" else part.rstrip("s") + "s", {}).get(what[1], ()) if isinstance(what, tuple) and what[0] == "drawing" else ()
        return control in _TEARS or any(k.startswith("tears") for k in says)

    def _weeps(self) -> None:
        """Puts the skin of its tears among what is drawn of it (`tears.py`), from the first time that they are spoken of."""
        F = self.plain
        if not tears.lay(F):
            warnings.warn_explicit(f"{self!r}: no face is found under its eyes for tears to run down: they don't show", UserWarning, *call_site())
            return
        skin_, own, rest, _ = _skins(F.file, tears.NAME, None)
        s = rigs.BentSurface(rigs.Bent(self.rig, len(self.meshes), skin_, own[0] if own else None, 0), mesh=rest, uvs=np.zeros(2 * len(rest[0]) // 3), key=tears.NAME, type_name="Mesh")
        surface_look(s, "Figure", material=None, color=(1.0, 1.0, 1.0), default=(1, 1, 1), metalness=1.0, roughness=tears.ROUGH)
        s.opacity, s.double_sided, s.casts_shadows = tears.MIRRORS, False, False
        self.meshes = [*self.meshes, tears.NAME]
        self._drawn.append(s)
        self.node.add(s)

    def _step(self, name) -> ValueTracker:
        it = self._itself
        if name not in it._steps:
            got = it._steps[name] = it._own(ValueTracker(0.0))
            got.node._called = repr(it), f"its walk: {' '.join(name)}"
            it._unsettled = True
        return it._steps[name]

    def _turned_now(self) -> dict:
        """How its wheels and what follows it are turned at this line of the script, as its walks have left them."""
        steps = {n: v for n, v in self._itself._steps.items() if n[0] == "bone"}
        return dict(zip(steps, now([current_value(v) for v in steps.values()], "a wheel").tolist())) if steps else {}

    # -- an act of it ------------------------------------------------------------------------
    def _starts(self, poses) -> Pose:
        controls = (c for p in poses for c in p if c not in (("gaze", "at"), *(("gaze", k) for k in HAPPENS)) and c[0] != feels.FEELS and not (isinstance(c[1], tuple) and c[1][0] in ("holds", "hits", "once")))
        return self._pose_of(dict.fromkeys([*self.plain.stands, *controls, *self._all_said(), *self._of_hands(poses)]))

    def _elsewhere(self, start: Pose, poses) -> Pose | None:
        now_ = self._starts(poses)
        return now_ if any(abs(v - start.get(c, self._at_rest(c))) > 1e-9 for c, v in now_.items()) else None

    def _ways_through(self, keys, start: Pose, **how) -> dict:
        with at_one_line():
            return self._ways_from(keys, start, **how)

    def _ways_from(self, keys, start: Pose, *, blinks=(), begins=None, within=None, overlap=None, push=0.0, when=None, left=frozenset(), **_round) -> dict:
        F, c, seen, self._when = self.plain, self._controls, [], when

        def laden(hand, t):
            """Whether it has something in it by a second of the act, as the poses say it."""
            said = [w[1] if h == hand else None for u in sorted(keys) if u <= t for h, w in keys[u] if isinstance(w, tuple) and w[0] == "holds" and (h == hand or not self._puts(h))]  # puts it down, or on
            return said[-1] is not None if said else self._in_hands(start, when).get(hand) is not None

        self._poses, self._all_takes, self._began = {}, [], start
        keys = F._past_shoulder(F._raised_for(keys, start, self._place_here, self._there_here, laden), start, self._place_here, self._there_here)
        plain, takes = self._takes_apart(keys)
        plain = {t: dict(says) for t, says in plain.items()}  # an act may ask twice
        self._goes_with_seats(plain)
        self._holds_out(plain, takes, start, when)
        self._sets_down(plain, takes, start, when)
        self._uses(plain, takes)
        takes = self._all_takes = self._together(plain, takes, start, when)
        self._poses = plain
        self._puts_it_on(plain, takes, start)
        self._comes_along(plain, takes, start, when, self._late(overlap))
        look_anew(plain, start)
        for t, says in plain.items():
            if ("gaze", "at") in says:
                seen.append((float(t), says.pop(("gaze", "at"))))
        starts = [(float(t), much) for t, says in plain.items() if (much := says.pop(("gaze", "startled"), 0.0))]
        greets = self._greets(plain, seen, starts, start, when)
        blinks = (*blinks, *(at + looks.STARTLED_LIDS for at, much in starts if much > .1))
        seen = self._looks_off(seen, plain, takes, start, begins or {}, when)
        felt = F.feels(plain, begins or {}, start, within=within, overlap=overlap, push=push)
        seen = [(t, (g, head, b and not any(0 <= t - at < .8 for at, _ in starts), body)) for t, (g, head, b, body) in seen]  # its lids have just been down
        stops, has = [t for t, _, _ in takes], self._in_hands(start, when)
        had = lambda hand, t: next((what if what is None else holding.holding(what.of) for at, h, what in reversed(takes) if h == hand and at <= t + 1e-6), has.get(hand))  # noqa: E731
        laden = lambda hand, t: had(hand, t) is not None  # noqa: E731
        late = self._late_now = self._late(overlap)
        gives = {hand: [u + BOTH_HOLD + .08 for of, u in self._taken_from(hand, takes, late, start, when) if of is had(hand, u)] for hand in (*c.hands, *F.chains)}
        off = self._kept_off(dict.fromkeys(what.of for _, _, what in takes if what is not None))
        self._stood = {}
        through = _Asked(self, lambda keys, place, there: F.ways(keys, start, within=within, overlap=overlap, push=push, begins=begins, place=place, there=there, stops=stops, off=() if self._can_clear() else off, laden=laden, gives=gives))
        faces = self._rests(plain, start, through, when)
        self._fits(plain, takes, start, through, late, when)
        clears = self._arms_clear(plain, start, through, late, begins, when)
        if clears is not None:
            clears.hands()  # before it is known how what they take and let go of lies
        steps = self._through_hands(plain, takes, start, through, late, when) if takes or has else {}
        self._all_used()
        self._elbows_along(plain, takes, start, steps, through, late, has)
        self._elbows_home(plain, start)
        if takes or has:
            self._comes_over(plain, takes, start, through, late, off)
        if clears is not None:
            clears.elbows()
        if takes or has:
            steps = steps | self._clears(plain, takes, start, through, late, when)
        if clears is not None and when is not None:
            clears.left()
        ways = through({t: Pose(says, c) for t, says in plain.items()}) | steps | {c: _Happens(at, c) for word, at in (("startled", starts), ("greets", greets)) for c in happens(word, at, 0.0)} | self._sinks(plain, takes, start, when, late) | felt | faces
        if not seen and not blinks:
            return ways
        now_at = {w: v for w, v in start.items() if w[0] == "gaze" and isinstance(w[1], tuple) and v > .5}
        first = next((w[1][1] for w in now_at if w[1][0] == "eyes"), None)
        head, share = next((w[1][1:] for w in now_at if w[1][0] == "head"), (first, 0.0))
        trunk = next((w[1][1:] for w in now_at if w[1][0] == "body"), (None, 0.0) if any(w[1][0] == "head" for w in now_at) else (head, share))
        seen.sort(key=lambda g: g[0])
        began = [(0.0, (first, share, True, share))] if head == first else [(0.0, (head, share, True, share)), (0.0, (first, None, True, None))]  # its eyes left what its head is still turned to
        anew = seen and seen[0][0] <= 0 and seen[0][1][1] is not None  # looks from its first moment on
        gazes = Gazes(seen if anew else [*began, *seen], self._looks_round(start), min(max(start.get(("gaze", ("stays", head)), 0.0), 0.0), 1.0), None if anew and seen[0][1][3] is not None else trunk, left)
        t = np.array([max(s, 0.0) for s, _ in gazes.looks])
        values = {w: np.broadcast_to(v, t.shape) for w, v in start.items() if w[0] != "gaze"} | {w: way(t) for w, way in ways.items()}
        values, over = self._numbered(values, [*(g for _, (g, *_) in gazes.looks), *([gazes.trunk[0]] if gazes.trunk else [])])
        Gazes.measured(swap := Gazes([(s, (over.get(g, g), *how)) for s, (g, *how) in gazes.looks], {over.get(g, g): v for g, v in gazes.was.items()}, trunk=gazes.trunk and (over.get(gazes.trunk[0], gazes.trunk[0]), gazes.trunk[1]), left={over.get(g, g) for g in left}), F, values)
        gazes.timed, gazes.sides = swap.timed, swap.sides
        shown = [w for w in gazes.values(t) if w != _LIDS and w[1][1] is not None] if seen else []
        old = [w for w in start if seen and w[0] == "gaze" and isinstance(w[1], tuple) and w[1][0] != "round" and start[w] > 1e-9 and w not in shown]
        return ways | {w: _Looking(gazes, w, blinks, 0.0 if anew else start.get(w, 0.0)) for w in (*shown, *old, _LIDS)}  # what it looked at before is over where it looks from the first moment on

    def _greets(self, plain, seen, starts, start, when) -> list:
        """When it greets somebody with its face and how much: as a pose says, and by itself as its eyes first come to one that it has not looked at before, unless it is startled then or has a face for something else."""
        said = {t: float(says.pop(("gaze", "greets"))) for t, says in plain.items() if ("gaze", "greets") in says}
        out, it = [(float(t), v) for t, v in said.items() if v], self._itself

        def who(goal):
            of = getattr(getattr(goal, "at", None), "of", None)
            of = getattr(of, "figure", of)
            return None if of is None or of is it or not hasattr(of, "_controls") else id(of)

        def dark(t):
            """Whether its face says something then that a greeting would be wrong with."""
            says = {}
            for u in sorted(plain):
                if u <= t + .4:
                    says |= {c: v for c, v in plain[u].items() if c[0] in ("feels", feels.FELT, "left brow", "right brow")}
            says = {**start, **says}
            return any(v > .25 and isinstance(c[1], tuple) and c[1][-1] in GRIM for c, v in says.items() if c[0] in ("feels", feels.FELT, "left brow", "right brow"))

        earlier = lambda w: w is not when and w.begun and (when is None or when.play is None or w.play < when.play or w in when.over)  # noqa: E731  acts that were played before it
        met = {who(w[1][1]) for w, v in start.items() if w[0] == "gaze" and isinstance(w[1], tuple) and w[1][0] == "eyes" and v > .5} | {w for p, them in it._met.items() if earlier(p) for w in them}
        now_ = set()
        if when is not None:
            it._met[when] = now_
        for t, (goal, *_) in sorted(seen, key=lambda g: g[0]):
            if (one := who(goal)) is None or one in met | now_:
                continue
            now_.add(one)
            if t > 0 and self._can_greet() and not any(abs(t - at) < 1.2 for at, much in starts if much > .1) and not any(-.3 < u - t < 1.0 for u in said) and not dark(t):
                out.append((float(t), MEETS))
        return out

    def _looks_off(self, seen, plain, takes, start, begins, when) -> list:
        """The looks of an act, `[(second, (goal, ...))]`, and one ahead as a hand sets out to bring what is looked at to a place where its own eyes don't see it, an ear, the nape: nobody turns after that, and one's head is still before it comes."""
        F, has, out = self.plain, self._in_hands(start, when), list(seen)
        if not F.sees or "mouth" not in F.own_places:
            return out
        with at_one_line():
            S = F._at_rest
            unseen = lambda place: float(F._in_sight(Goal(place), S, {})[0]) < .5  # noqa: E731
            of = lambda g: holding.held(g.at.of) if g is not None and isinstance(g.at, Follows) and hasattr(g.at.of, "get_center") else None  # noqa: E731
            now_at = next((w[1][1] for w, v in start.items() if w[0] == "gaze" and isinstance(w[1], tuple) and w[1][0] == "eyes" and v > .5), None)
            for t, says in sorted(plain.items()):
                for (hand, w), v in says.items():
                    if not (t > 0 and v and hand in self._controls.hands and isinstance(w, tuple) and w[0] == "on" and isinstance(w[1], Goal) and isinstance(w[1].at, str) and w[1].at in F.own_places and unseen(w[1].at)):
                        continue
                    thing = next((None if what is None else holding.holding(what.of) for u, h, what in sorted(takes, key=lambda e: -e[0]) if h == hand and u <= t), has.get(hand))
                    leaves = min((begins[k] for k in begins if (k[0] if isinstance(k, tuple) else k) == t and (not isinstance(k, tuple) or k[1] in (hand, (hand, w)))), default=t - .7)
                    before = max((s for s, _ in out if s <= t), default=None)
                    at = now_at if before is None else next(g for s, (g, *_) in out if s == before)
                    if thing is None or of(at) is not thing or before is not None and before > leaves:
                        continue
                    out = sorted([*out, (max(leaves + LOOKS_OFF, (before or 0.0) + .1), (None, .45, True, .45))], key=lambda e: e[0])
        return out

    def _can_greet(self) -> bool:
        """Whether it does anything by itself."""
        return self.plain.sees and float(current_value(self._itself.alive)) > 0

    def _by_where(self, poses) -> bool:
        self._when = None
        return self._itself._off is not None and self._can_clear() and bool(self._arms_reach(max(poses, default=0.0) + .5) or self._someone_walks()) or any(isinstance(c[1], tuple) and (c[0] == "hips" and c[1][0] == "on" or c[1][0] == "against") and v and isinstance(c[1][1].at, Follows) for p in poses.values() for c, v in p.items())

    def _someone_walks(self) -> bool:
        """Whether another figure walks in the play that an act of it is about to begin in."""
        play = max((w.play for w in list(holding._PLAYED) if (f := w.figure()) is not None and getattr(f, "_me", None) is self._me), default=None)
        return play is not None and any(w._during[0] == play for h in on_stage(self._itself.node) for f in h.get_family() if isinstance(f, Figure) and f._me is not self._me for w in (f._me.of() or f)._walks)

    def _goes_with_seats(self, plain) -> None:
        """Who sits down on a thing is turned with it from then on."""
        for t, says in plain.items():
            for goal in [c[1][1] for c, v in says.items() if c[0] == "hips" and isinstance(c[1], tuple) and c[1][0] == "on" and v and isinstance(c[1][1].at, Follows) and hasattr(c[1][1].at.of, "get_center")]:
                with self._as_at(t):  # as it stands by then
                    says |= {("hips", ("along", goal)): 1.0} | {("hips", ("was", goal, i)): float(v) for i, v in enumerate([*self._ways_now(goal, {}), *self._place_here(goal)])}

    def _rests(self, plain, start, through, when=None, alone: bool = False) -> dict:
        """What parts of its body rest on from each pose that says so on (`leaning`): the face that each thing has there is found, and what the part was against before is left. The ways of what tells of
        faces, which are there from the first: what goes from one to the other is how much of the part is on it. `when` it is worked out as it plays it says what stops short. `alone`: for a picture of the act by itself,
        in which things have a place and no ways of their own."""
        names, had = self._controls.rests, {}
        on = {(c[0], c[1][1]) for c, v in start.items() if isinstance(c[1], tuple) and c[1][0] == "against"}
        if not any(c[0] in names and isinstance(c[1], tuple) and c[1][0] in ("against", "leaves", "pushes") for says in plain.values() for c in says):
            return {}
        F, asked = self.plain, []
        for t in sorted(plain):
            says = plain[t]
            for name in names:
                its = {k: v for k, v in says.items() if k[0] == name and isinstance(k[1], tuple) and k[1][0] in ("against", "leaves", "where", "pushes")}
                for k in its:
                    if k[1][0] != "against":
                        del says[k]
                goal, hard = next((k[1][1] for k in its if k[1][0] == "against"), None), its.get((name, ("pushes",)))
                if goal is None and (name, ("leaves",)) not in its:
                    if hard is not None:
                        raise ValueError(f"{name}: `pushes` is how hard it works at what it rests `against`: say that beside it")
                    continue
                says |= {(n, ("against", g)): 0.0 for n, g in on if n == name and g != goal}
                if goal is None:
                    says |= {(name, ("works", i)): 0.0 for i in range(3)} | {(name, k): 0.0 for k in "xyz" if name.endswith(" elbow") and (name, k) not in says}
                    continue
                asked.append((t, name, goal, next((k[1][2] for k in its if k[1][0] == "where"), None), hard, (name, goal) in on and start.get((name, ("against", goal)), 0.0) > 1e-6))
                on.add((name, goal))
        bare = {t: {c: v for c, v in says.items() if not (isinstance(c[1], tuple) and c[1][0] == "against")} for t, says in plain.items()}
        ahead = _Ahead(self, bare, Pose({c: v for c, v in start.items() if not (isinstance(c[1], tuple) and c[1][0] in ("against", "along", "face") and c[0] in names)}, start.of), through)
        seen = {}
        for t, name, goal, at, hard, was in asked:
            stands = ahead.then(t)
            (A, b), S = stands.at, stands[1]
            size = float(np.linalg.norm(A[:, 0]))
            its = np.concatenate([np.stack([F._goes(S, bone, p)[0] for bone, p in P]) for _, P, _ in leaning.skins_of(F, name)])
            near = its.mean(0)
            about = float(np.clip(1.5 * np.linalg.norm(its - near, axis=1).max(), .15 * F._leg, F._leg))
            thing = goal.at.of
            tris = thing.figure._itself._skin_round(thing, 2.5 * about * size) if isinstance(thing, Part) else skin.of(thing)
            if tris is None:
                raise ValueError(f"{name}: what it is to rest against has no skin that is known, {thing!r}")
            own = lambda p: np.linalg.solve(A, np.asarray(p, float).reshape(-1, 3).T - b[:, None]).T  # noqa: B023, E731
            if at is not None:
                at = own(now(tuple(at.get_center())[:3], "a place") if hasattr(at, "get_center") else at)[0]
            elbow = name.endswith(" elbow")
            if elbow:  # it comes down on what is before it
                near = near + F._leg * np.array([0.0, -.12, .35]) if at is None else at + F._leg * np.array([0.0, 0.0, .1])
            got = (leaning.top_of(own(tris).reshape(-1, 3, 3), near, .3 * F._leg) if elbow else None) or leaning.face(own(tris).reshape(-1, 3, 3), near, about, at)
            place, n, u, rows = got
            if name == "hips" and n[2] > .8:
                raise ValueError(f"hips: they come down on {thing!r} from above; who sits on a thing says {{'hips': {{'at': it}}}}")
            with self._as_at(t):
                middle, (x, z) = self._place_here(goal, t), np.reshape(self._ways_now(goal, {}), (2, 3))
            W = _frame(x[None], z[None])[0]
            W = np.eye(3) if alone else W
            told = [*(W.T @ (place - middle)), *(W.T @ n), *(W.T @ u), *rows]
            says = plain[t]
            if elbow:
                half = (F.arm_at(S, name.split(" ")[0])[0] + self._hand_in(S, name.replace("elbow", "hand"))) / 2  # out toward where it comes down
                goes = T.unit((place - half)[None])[0]
                says |= {(name, k): float(v) for k, v in zip("xyz", goes * (1, -1, 1)) if (name, k) not in says}
            says |= {(name, ("along", goal)): 1.0} | {(name, ("face", goal, i)): float(v) for i, v in enumerate(told)}
            rows = had.setdefault((name, goal), [(0.0, [start.get((name, ("face", goal, i)), 0.0) for i in range(len(told))])] if was else [])
            rows.append((t, told))
            says |= {(name, ("works", i)): float((hard or 0.0) * v) for i, v in enumerate(-n * (1, -1, 1))}
            seen[t, name] = goal, own(tris).reshape(-1, 3, 3), size
        flat = {}
        for (name, goal), rows in had.items():
            at, faces = [0.0], [rows[0][1]]
            for (u, last), (t, told) in zip(rows, rows[1:]):  # it comes to another place of the same thing
                if t > at[-1]:
                    at += [max(t - .5, (u + t) / 2, at[-1] + 1e-4)] * (last != told) + [t + 2e-4]
                    faces += [last] * (last != told) + [told]
            flat |= {(name, ("face", goal, i)): Way(np.array(at), np.array([float(f[i]) for f in faces]), np.zeros(len(at))) for i in range(len(rows[0][1]))} | {(name, ("along", goal)): Way(np.zeros(1), np.ones(1), np.zeros(1))}
        if when is None:
            return flat
        ahead = _Ahead(self, {t: {c: v for c, v in says.items() if not (isinstance(c[1], tuple) and c[1][0] == "works" and c[0] in names)} for t, says in plain.items()}, start, through)
        for (t, name), (goal, tris, size) in seen.items():
            stands = ahead.then(t)
            as_ = next(w[1] for n, w in stands[0] if n == name and isinstance(w, tuple) and w[0] == "against" and float(stands[0][n, w]) > .5)
            if (off := leaning.short(F, name, as_, stands[1], {**stands[0], (name, ("against", as_)): 1.0}, tris)) > SHORT * F._leg:
                warnings.warn(ReachWarning(f"{self._itself!r}: its {name} stop{'' if name == 'hips' else 's'} {off * size:.2g} short of {goal.at.of!r}, which it is to rest against at {t:g} s: its feet, or its seat, stay where they are, so have it stand or sit nearer" + (", with the edge of that under the elbow" if name.endswith(" elbow") else "")), stacklevel=2)
        return flat

    def _short_of(self, act, only=None) -> dict:
        """How far each hand and limb stops short of where a pose of an act has it, all else being as it is at this line of the script (`rig.misses`). One that goes on having what it has is there."""
        F, out, moments = self.plain, {}, sorted(act._poses)
        ways, late = {**act._stay, **act._ways}, self._late(act._how.get("overlap"))
        ahead = _Ahead(self, act._poses, act._start, lambda keys: ways)
        for hand in (*self._controls.hands, *F.chains):
            goal_of = lambda p: next((c[1][1] for c, v in p.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v == 1), None)  # noqa: B023, E731
            its = [(t, g) for t in moments if (g := goal_of(act._poses[t])) is not None and not isinstance(g.at, (str, Meets)) and not g.passes]
            if not its or hand in F.chains and F.chains[hand].limb.stands:
                continue
            long, size = self._arm_reach(hand), float(np.linalg.norm(self._stands_at()[0][:, 0]))
            for t, g in its:
                if only is not None and (hand, t) not in only:
                    continue
                until = next((u for u in moments if u > t and any(c[0] == hand for c in act._poses[u])), math.inf)
                offs = []
                for u in dict.fromkeys((late(hand, t), min(late(hand, t) + LATER, .5 * (late(hand, t) + until)))):
                    _, S, wants = ahead.then(u)
                    if hand in wants:
                        at = F._goes(S, F.chains[hand].limb.bones[-1], F.chains[hand].end)[0] if hand in F.chains else S.matrix(F.card.side(F.card.body["hand"], hand.split(" ")[0]))[0, :3, 3]
                        offs.append(float(np.linalg.norm(at - np.asarray(wants[hand], float)[0])))
                if offs and min(offs) > SEEN * long:
                    out[hand, t] = min(offs) * size, long * size
        return out

    def _hand_in(self, S, hand: str) -> np.ndarray:
        """Where a hand is of a rig that stands so, in the figure's own space."""
        bone, M = self._goes_with(hand)
        return (S.matrix(bone) @ M)[0, :3, 3]

    def _sinks(self, plain, takes, start, when, late) -> dict:
        """What the weight of a thing does that goes from one hand to another, its own or somebody's: the one that takes it over gives way under it, and the other comes up as it is rid of it.
        And what a blow does to the hand that steadies the thing."""
        has, hands, rows = self._in_hands(start, when), self._controls.hands, {}
        own = [(late(h, t), h, None if what is None else holding.holding(what.of)) for t, h, what in takes]
        for t, hand, of in own:
            if of is None or hand not in hands or has.get(hand) is of:
                continue
            who = of.in_hand()
            if any(o is of for h, o in has.items() if h != hand) or any(u < t - .05 and h != hand and o is of for u, h, o in own) or who and of.hands[who - 1][0]() is not self._itself or any(u < t - .05 for u in self._by_others(of, when)):
                rows.setdefault(hand, []).append((t + .03, -self._heavy(of, hand), *WEIGHS[1:]))
        for hand in hands:
            for of, u in self._taken_from(hand, takes, late, start, when):
                if next((o for t, h, o in sorted(own, key=lambda e: -e[0]) if h == hand and t <= u + 1e-6), has.get(hand)) is of:
                    rows.setdefault(hand, []).append((u + BOTH_HOLD, IS_RID * self._heavy(of, hand), *WEIGHS[1:]))
        is_on = lambda hand, t: next((g for says in [*(plain[u] for u in sorted(plain, reverse=True) if u <= t), start] for (h, w), v in says.items() if h == hand and isinstance(w, tuple) and w[0] == "on" and v > .5 for g in [w[1]]), None)  # noqa: E731
        for t, blow, hard in [(t, h, float(v)) for t, says in plain.items() for (h, w), v in says.items() if w == ("hits",) and v > 0 and h in hands]:
            for hand in hands:
                g, there = is_on(hand, t), is_on(blow, t)
                if hand != blow and (hand, ("hits",)) not in plain[t] and g is not None and there is not None and isinstance(g.at, Follows) and not isinstance(g.at.of, Part) and hand in self.plain.swinging:
                    far = np.linalg.norm(np.subtract(self._place_here(g, t), self._place_here(there, t))) / self.plain.swinging[hand][1]
                    if far < 1:
                        rows.setdefault(hand, []).append((t, SHAKEN[0] * min(hard, 1.5) * float(1 - far * far), *SHAKEN[1:]))
        left = {hand: v for hand in hands if abs(v := start.get((hand, ("sinks",)), 0.0)) > 1e-6}
        return {(hand, ("sinks",)): _Sinks(rows.get(hand, []), left.get(hand, 0.0)) for hand in {**rows, **left}}

    def _heavy(self, of, hand: str) -> float:
        """How far a hand gives way under a thing, in arms: by how much room that takes, against its own."""
        shape = self.plain.hand(hand.split(" ")[0])
        if shape is None or (thing := of.thing()) is None or (tris := skin.of(thing)) is None:
            return 0.0
        long = float(np.linalg.norm(shape.knuckles - shape.wrist)) * float(np.linalg.norm(self._stands_at()[0][:, 0]))
        return WEIGHS[0] * float(np.clip((.6 * skin.weight(tris)[1]) ** (1 / 3) / long, .1, 1.0))

    def _on_its_way(self, act, state) -> frozenset:
        """What it hasn't turned away from altogether as the act begins, of what it has looked at: the act that has it look elsewhere is over before its head has come round."""
        it = self._itself
        looks_, it._looking = [a for of in it._looking if (a := of()) is not None and a is not act], [*(of for of in it._looking if of() is not act), weakref.ref(act)][-8:]
        for last in reversed(looks_):
            on = {c: w for c, w in last._ways.items() if c[0] == "gaze" and isinstance(c[1], tuple) and c[1][0] in ("head", "body") and c[1][1] is not None}
            if on:
                went_, lasts = state.since(act, last) or (0.0, 0.0)
                t = last._told_at(went_ / lasts) if lasts else last._whole
                return frozenset(c[1][1] for c, w in on.items() if abs(float(w(t))) > 1e-6) if t < last._whole else frozenset()
        return frozenset()

    @staticmethod
    def _looks_round(says) -> dict:
        """Which way round it has turned to what it has looked at, and whether anything of a look is there still, as `Gazes` asks."""
        there = {w[1] for (n, w), v in says.items() if n == "gaze" and isinstance(w, tuple) and w[0] in ("head", "body") and abs(v) > 1e-6}
        return {g: (says.get(("gaze", ("round", g)), 0.0), g in there) for g in dict.fromkeys(w[1] for n, w in says if n == "gaze" and isinstance(w, tuple) and w[0] in ("head", "body", "round")) if g is not None}

    def _value_of(self, way, t):
        return way.at(t) if isinstance(way, holding.Steps) else way(t) if isinstance(way, (_Looking, _Happens, _Sinks)) else went(way, t)

    def _fits(self, plain, takes, start, through, late, when=None) -> None:
        """Has a hand that takes or pinches a thing close as far as that is thick (`grasp.py`), unless a pose says itself how its fingers are: it comes open and closes as it
        is there. Once it has it no longer, or another hand has taken it, it is loose again."""
        F, c, self._refits, self._closed, self._taken_at, self._elbows, self._all_takes, self._began, self._goes_round = self.plain, self._controls, {}, {}, {}, set(), takes, start, {}
        self._from_above, self._sits = {}, {}  # `{(a hand, a pose's second): as `_goes_up`}`; and `{a hand: [(a second, what of, how far that has gone in it)]}`
        for hand in (*c.hands, *F.chains):
            shape = F.hand(hand if hand in F.chains else hand.split(" ")[0])
            if shape is None or hand in c.hands and "index" not in shape.bones:
                continue
            of = lambda says, kind: {k[1][1]: v for k, v in says.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == kind}  # noqa: B023, E731
            fitted, no = start.get((hand, ("fitted",)), 0.0) > .5, {(hand, ("fitted",)): 0.0}
            has, moments = self._in_hands(start, when).get(hand), sorted(plain)
            along = has is None and any(k[0] == hand and isinstance(k[1], tuple) and k[1][0] == "along" and v > .5 for k, v in start.items())  # whether it has hold of what stays, and is turned for that
            now_ = {k: v for k, v in start.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] in ("drawing", "curl", "joint", "leans", *(("fingers", "palm") if hand in F.wrists else ()))}
            free = no | {(hand, ("joint", f, k)): 0.0 for f, bones in shape.bones.items() for k in range(len(bones) * (1 + shape.wraps))}
            upright = {(hand, ("leans", i)): 0.0 for i in range(3)} if hand in c.hands else {(hand, (w, i)): 0.0 for w in ("fingers", "palm") for i in range(3)} if hand in F.wrists else {}
            loose = free | ({(hand, k): v for (_, k), v in c.pose({hand: "relaxed"}).items()} if hand in c.hands else {})
            lost = sorted((u, what) for what, u in self._taken_from(hand, takes, late, start, when))
            if fitted and has is None and moments and any(k[0] == "holds" and k[1][0].hands[k[1][1] - 1][1] == hand for k in start) and not any(v > .5 and isinstance(g.at, Follows) for g, v in of(start, "on").items()):
                lost.insert(0, (0.0, None))  # that was while others acted
            told_so = None
            for t, after in zip([-math.inf, *moments], [*moments, math.inf]):
                says = plain.get(t, {})
                got = [what for at, h, what in takes if at == t and h == hand]
                if own := {k: v for k, v in says.items() if k[0] == hand}:
                    if own == told_so and fitted and not got and has is None and any(isinstance(g.at, Follows) for g, v in of(says, "on").items() if v > .5):
                        for k in own:  # it has hold of that, just so: said again, it stays there
                            del says[k]
                    told_so = own
                takes_it = None if not got or got[-1] is None else holding.holding(got[-1].of)
                again, has = takes_it is not None and takes_it is has, takes_it if got else has
                if t > -math.inf:
                    until = min([*(at for at, h, what in takes if at > t and (h == hand) != (what is not None and holding.holding(what.of) is has)), *(u for u, what in lost if u > t and what is has and has is not None)], default=math.inf)  # puts it down or takes another, or another hand takes it, somebody else's too
                    fit = functools.partial(self._fit, hand, shape, t, got[-1] if got else None, bool(got), again, has, start, plain, through, fitted, until, late=late)
                    said, fits = dict(says), fit()
                    if along and fits is None and has is None and (any(of(says, "on").values()) or (hand, ("off",)) in says):
                        says |= {k: 0.0 for w in ("fingers", "palm") for i in range(3) if (k := (hand, (w, i))) not in says}
                        along = False
                    along |= any(of(says, "along").values())
                    along = along and takes_it is None  # from then on it is held as it was taken
                    if takes_it is not None and not again:
                        self._refits[hand, t] = fit, fits, said
                    if fits is None:
                        lets_go = bool(got) and got[-1] is None and fitted
                        if any(now_.get(k) for k in upright) and not lets_go and has is None and (any(of(says, "on").values()) or (hand, ("off",)) in says):
                            says |= upright  # it goes elsewhere
                            now_ = {**now_, **upright}
                        if t > 0 and lets_go and not of(says, "curl") and not any(of(says, "drawing").values()):  # it has it until there, and opens then
                            says |= {k: v for k, v in now_.items() if k[1][0] not in ("fingers", "palm")}  # how it is turned goes on by itself, or as `_brings` has it
                            v = t + min(.35, .5 * (after - t))
                            plain[v] = {**loose, **plain.get(v, {})}
                            fitted = False
                        elif fitted and (of(says, "curl") or any(of(says, "drawing").values()) or (hand, ("off",)) in says and has is None or has is None and (got or any(of(says, "on").values()))):
                            own = of(says, "curl")
                            says |= {**(loose if not any(of(says, "drawing").values()) else free), **{(hand, ("curl", f)): v for f, v in own.items()}}
                            fitted = False
                    else:
                        closed, open_ = fits
                        room = min(max(late(hand, t) - t, .06) + .06, .45 * (after - t))
                        if t > 0 and room > .05 and not again and (got or has is None):
                            says |= open_
                            plain[t + room] = {**plain.get(t + room, {}), **closed}
                            self._closed.setdefault(hand, []).append((t, t + room))
                        else:
                            says |= closed
                            self._closed.setdefault(hand, []).append((t, t))
                        fitted, now_ = True, {**now_, **closed, **{k: says[k] for k in upright if k in says}}
                for u in [u for u, what in lost if t <= u < after and (what is None or what is has)]:
                    if fitted and (has is not None or not u):  # another has it now, and this one opens behind it
                        has, fitted = None, False
                        u = u + min(BOTH_HOLD, .3 * (after - u)) if u else u  # once the other's fingers are round it
                        v = u + min(.35, .9 * (after - u))
                        plain[u] = {k: v for k, v in now_.items() if k[1][0] not in ("fingers", "palm")} | plain.get(u, {})  # as it is turned, until it goes
                        plain[v] = {**loose, **plain.get(v, {})}

    def _hand_there(self, hand: str, stands):
        """A hand as it `stands` at a second, by its bones as thick as their skin: what another goes round that takes a thing from it."""
        F, (_, S, _), (A, b) = self.plain, stands, stands.at
        shape = F.hand(hand if hand in F.chains else hand.split(" ")[0]) if hand in F.chains or hand in self._controls.hands else None
        return None if shape is None else skin.of_bones([(np.asarray(p, float), thick) for p, thick in shape.bones_at(S)]) @ A.T + b

    def _fits_there(self, plain, hand: str, t, there: tuple, beside=None) -> bool:
        """Has a hand that takes a thing close on it as it is by then, moved so (`there`) from where this line of the script has it, and go round the hand that has it (`beside`)."""
        fit, was, said = self._refits.get((hand, t), (None, None, None))
        if fit is None:
            return False
        if was is None:  # it lies on that hand, or did
            says, plain[t] = plain[t], {c: v for c, v in plain[t].items() if c[0] != hand} | {c: v for c, v in said.items() if c[0] == hand}
            if (now_ := fit(there=there, giver=beside)) is not None:
                plain[t] |= now_[0]
            elif not any(c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "held" for c in plain[t]):
                plain[t] = says
                return False
            return True
        says, own = plain[t], {c for fits in was for c in fits}
        plain[t] = {c: v for c, v in says.items() if c not in own} | {c: said[c] for c in own if c in said}  # as the pose says it, not as it was fitted before
        if (now_ := fit(there=there, giver=beside)) is None:
            plain[t] = says
            return False
        closed, open_ = now_
        for u, old in plain.items():
            if all((says if u == t else old).get(c) == v for c, v in was[0].items()):
                old |= closed
            elif u == t:
                old |= open_
        return True

    def _comes_over(self, plain, takes, start, through, late, off) -> None:
        """Has a hand come to a thing, and go from it, over the edge of what that lies on (`off`, `_kept_off`), its fingers too: where on its way some of it would go through that,
        it passes as much higher."""
        F, size = self.plain, float(np.linalg.norm(self._stands_at()[0][:, 0]))
        for hand in self._controls.hands:
            shape, its = F.hand(hand.split(" ")[0]), [(t, what) for t, h, what in takes if h == hand and what is not None]
            if shape is None or not its or not off:
                continue
            long = size * float(np.linalg.norm(shape.knuckles - shape.wrist))
            along = np.linspace(0, 1.7 * long, 6)[:, None] * [1.0, 0, 0]
            for t, what in its:
                of, there = self._taken_at.get((hand, t), (None, None))
                at = np.asarray(goal_now(Goal(what.of)) if of is None else holding.moved(there, of.middle()), float)
                before, after = (f((u for u in plain if (u < t if f is max else u > t)), default=d) for f, d in ((max, 0.0), (min, t + 1.0)))
                for middle, turn, half in off:
                    q = (at - middle) @ turn
                    k = int(np.argmax(np.abs(q) - half))
                    way = np.sign(q[k]) * turn[:, k]  # the side of it that the thing is on
                    if abs(q[k]) < half[k] or (np.delete(np.abs(q) - half, k) > 0).any():
                        continue
                    for a, z in ((before, late(hand, t) - .1), (t + .1, after)):
                        for _ in range(3):
                            some = np.r_[late(hand, t), np.linspace(a, z, max(int((z - a) * 30), 2))]
                            M = self._foresees(plain, start, through).hands(hand, some, {(of, hand): there})
                            away = np.linalg.norm(M[:, :3, 3] - M[0, :3, 3], axis=1) > .6 * long  # and not where it is on it
                            p = M[:, None, :3, 3] + np.einsum("nij,mj->nmi", M[:, :3, :3], along) - middle
                            over = np.delete(np.abs(p @ turn) - half, k, 2).max(2) < .1 * long
                            deep = np.where(away[:, None] & over & (p @ way > -half[k] - 2 * long), half[k] + .12 * long - p @ way, -np.inf).max(1)
                            n = int(deep.argmax())
                            if deep[n] < .15 * long:
                                break
                            u = max(float(some[n]) - (late(hand, t) - t), before + .12 if a == before else 0.0)  # as it sets out it is where it was
                            on_way = Goal(tuple(float(v) for v in M[n, :3, 3] + (deep[n] + .1 * long) * way), hand)
                            on_way.passes = True
                            plain[u] = {**plain.get(u, {}), (hand, ("on", on_way)): 1.0}

    def _stands_about(self, near, reach: float) -> list:
        """What stands within `reach` of some places and may be in an arm's way (`clear`): `(the solid, its boxes)`. Nothing that is no larger than a hand, or in a hand, or on somebody, and nothing that it is in itself."""
        F, hand = self.plain, self._hand_long()
        own = {id(m) for h in on_stage(self._itself.node) for f in h.get_family() if isinstance(f, Figure) for m in f.get_family()}
        A, b = self._stands_at()
        body = np.array([A @ np.asarray(F.rig.bones[F.card.body[k]]["rest"], float)[:3, 3] + b for k in ("hips", "chest") if isinstance(F.card.body.get(k), str)]).reshape(-1, 3)
        large = lambda size: (size := np.sort(size))[2] > 3 * hand and size[1] > .3 * hand  # noqa: E731
        out = [(thing, [box]) for thing, box in zip(self._itself._off, self._kept_off())]
        own |= {i for thing, _ in out for i in _both_ids(thing)}
        for m, tris in self._others(None):
            p = tris.reshape(-1, 3)
            low, high = p.min(0), p.max(0)
            if id(m) in own or not large(high - low) or (np.maximum(np.maximum(low - near, near - high), 0.0) ** 2).sum(-1).min() > reach ** 2:
                continue
            turn = _own_ways(m)
            in_it = lambda box: len(body) and (clear.depth(body, box)[0] > 0).any()  # noqa: E731
            those = []
            for box, of in once((id(m), "pieces"), lambda tris=tris, turn=turn: clear.Solid(tris, turn)).near(near, reach, 3 * hand):
                if large(2 * box[2]):  # of what it stands in the bend of, a desk round a corner, a gate, there is what is no larger than itself: not of a hill, a room
                    those += [b for b in of if not in_it(b) and np.sort(2 * b[2])[1] < .6 * reach] if in_it(box) else of
            if those:
                out.append((m, those))
        return out

    def _who_stands_about(self, near, reach: float, ends: float, says) -> list:
        """The other figures within `reach` of some places that may be in an arm's way until a second of the act, `(the figure, the boxes round its trunk and its head)`, and as they come to be meanwhile (`clear.Moving`); not one it is joined
        with or rests on. `says`: all that the act says, with how much of it."""
        def there(f, acts=False):
            F, (S, at), out = f.plain, f._meanwhile(when, body=True, until=when.seconds(ends)) if acts else (f._state_now(), None), []
            if acts:  # and where it walks to
                A, b = (np.array(v) for v in zip(*(f._stands_in(when.play, s) for s in at)))
            else:
                A, b = (v[None] for v in f._stands_at())
            size = float(np.linalg.norm(A[0, :, 0]))
            ways = lambda bone: A @ S.matrix(bone)[:, :3, :3] @ np.asarray(F.rig.bones[bone]["rest"], float)[:3, :3].T / size  # noqa: E731
            goes = lambda bone, p: np.einsum("nij,nj->ni", A, np.asarray(F._goes(S, bone, p), float)) + b  # noqa: E731
            if balls := F.trunk[:-2]:
                W = ways(F.card.body["chest"])
                p = np.einsum("bni,nij->bnj", np.array([goes(bone, p) for bone, p, _ in balls]), W)
                half = .85 * size * np.array([r for *_, r in balls])[:, None, None]  # a body is round
                low, high = (p - half).min(0), (p + half).max(0)
                out.append((np.einsum("nij,nj->ni", W, (low + high) / 2), W, (high - low) / 2))
            if F._room is not None:
                bone, middle, half = F._room
                out.append((goes(bone, middle), ways(bone), np.tile(.85 * size * np.asarray(half, float), (len(A), 1))))
            moves = lambda box: max(np.ptp(v, 0).max() for v in box) > 1e-6  # noqa: E731
            return [clear.Moving([when.own(s) for s in at], box) if len(A) > 1 and moves(box) else tuple(v[0] for v in box) for box in out]

        of = lambda at: [f for f, *_ in at.joined.ends] if isinstance(at, Meets) else [at.of if isinstance(at.of, Figure) else at.of.figure if isinstance(at.of, Part) else None] if isinstance(at, Follows) else []  # noqa: E731
        rests = lambda name, w: isinstance(w, tuple) and w[0] in ("on", "against") and isinstance(w[1], Goal) and name != "gaze" and (name not in self._controls.hands or isinstance(w[1].at, Meets))  # noqa: E731
        told = {self._itself._me, *(f._itself._me for (name, w), v in says if v and rests(name, w) for f in of(w[1].at) if f is not None)}
        when = self._when if self._when is not None and self._when.play is not None else None
        A, b = self._stands_at()
        body = np.array([A @ np.asarray(self.plain.rig.bones[self.plain.card.body[k]]["rest"], float)[:3, 3] + b for k in ("hips", "chest") if isinstance(self.plain.card.body.get(k), str)]).reshape(-1, 3)

        def comes_near(f) -> bool:
            walks = when is not None and any(w._during[0] == when.play for w in f._itself._walks)
            stands = [f._stands_at()[1], *(f._stands_in(when.play, s)[1] for s in (np.arange(0.0, when.seconds(ends) + .25, .25) if walks else ()))]
            return min(np.linalg.norm(b - near, axis=1).min() for b in stands) < 3 * reach + 2.0 * (when is not None and f._acts_beside(when))

        out = []
        for h in on_stage(self._itself.node):
            for f in h.get_family():
                if isinstance(f, Figure) and f._me not in told and comes_near(f := f._me.of() or f):
                    acts = when is not None and f._acts_beside(when)
                    its = once((id(f), "body", acts and (id(when), round(ends, 3))), functools.partial(there, f, acts))
                    those = [box for box in its if clear.nearest(near, box, reach) and not (len(body) and clear.nearest(body, box))]
                    if those:
                        out.append((f, those))
        return out

    def _hand_long(self) -> float:
        """How long a hand of it is in the scene, to its knuckles."""
        A, _ = self._stands_at()
        return max((float(np.linalg.norm(A[:, 0]) * np.linalg.norm(h.knuckles - h.wrist)) for hand in self._controls.hands if (h := self.plain.hand(hand.split(" ")[0])) is not None), default=0.0)

    def _can_clear(self) -> bool:
        """Whether its arms are known well enough to go round things: one of another make has its hands go round what they take things from (`figure.round_box`)."""
        body = self.plain.card.body
        return {"arm", "hand", "chest"} <= set(body) and bool({"forearm", "elbow"} & set(body)) and any(self.plain.hand(h.split(" ")[0]) is not None for h in self._controls.hands)

    def _arms_reach(self, ends: float, says=()) -> list:
        """What stands about it at some time until a second, and who, as far as its arms reach. `says` as for `_who_stands_about`."""
        F, size = self.plain, float(np.linalg.norm(self._stands_at()[0][:, 0]))
        chest = np.asarray(F.rig.bones[F.card.body["chest"]]["rest"], float)[:3, 3]
        near = np.array([A @ chest + b for A, b in (self._stands_then(u) for u in np.linspace(0.0, ends, max(int(2 * ends), 1) + 1))])
        reach = size * sum(F._arm_long("left"))
        return self._stands_about(near, 1.6 * reach) + self._who_stands_about(near, 1.3 * reach, ends, says)

    def _arms_clear(self, plain, start, through, late, begins, when=None) -> "_Clears | None":
        """What has the arms of an act go round what stands about its figure and not through that; None where there is nothing, or as long as nobody knows when it is played."""
        if not plain or self._itself._off is None or not self._can_clear() or when is not None and when.play is None:
            return None
        ends = max(plain) + .5
        carried = {i for _, _, what in self._all_takes if what is not None for i in _both_ids(what.of)}  # goes with them
        about = [(m, box) for m, its in self._arms_reach(ends, [e for says in (start, *plain.values()) for e in says.items()]) if id(m) not in carried for box in its]
        return _Clears(self, plain, start, through, late, begins, about, ends) if about else None

    def _elbow_out(self, hand: str, S, way) -> dict:
        """What a pose says of an elbow that is to go out to a `way` of the scene from its shoulder, of one that nobody has told that."""
        chest = self.plain.card.body["chest"]
        about = S.matrix(chest)[0, :3, :3] @ np.asarray(self.plain.rig.bones[chest]["rest"], float)[:3, :3].T
        out = T.unit(np.linalg.solve(self._stands_at()[0], np.asarray(way, float))[None])[0]
        return {**dict(zip([(f"{hand.split(' ')[0]} elbow", k) for k in "xyz"], ((about.T @ out) * (1, -1, 1)).tolist())), (hand, ("eased",)): 1.0}

    def _clears(self, plain, takes, start, through, late, when=None) -> None:
        """Has the fingers of a hand that has a thing lie on what that is taken from or put down on, a table, and close under it as it leaves that (`grasp.cleared`). One that came on it from above
        has it go up into its palm meanwhile, and down again before it puts it down: the ways of that."""
        F, c, it, slides = self.plain, self._controls, self._itself, {}
        ahead, size = None, float(np.linalg.norm(self._stands_at()[0][:, 0]))
        for hand in c.hands:
            shape = F.hand(hand.split(" ")[0])
            long = 1.0 if shape is None else size * float(np.linalg.norm(shape.knuckles - shape.wrist))
            joints = [] if shape is None else [(hand, ("joint", f, k)) for f, bones in shape.bones.items() for k in range(len(bones))]
            by = functools.partial(_by_joints, hand)
            of, held = self._in_hands(start, when).get(hand), {j: start.get(j, 0.0) for j in joints}
            held = None if of is None or start.get((hand, ("fitted",)), 0.0) < .5 else it._in_air.get(by(held), held)
            rises = it._goes_up.get(by(held)) if held else None
            spans, lie = [(0.0, of, held if rises is None else rises[1], rises)] if held else [], {}  # from when it has what in it, its fingers so, and how it came on that from above; and where a thing is that it comes to
            for comes, t in self._closed.get(hand, ()):
                what = next((what for at, h, what in reversed(takes) if h == hand and at <= t), of)
                if what is not None and all(j in plain[t] for j in joints):
                    of_ = holding.holding(what.of) if hasattr(what, "of") else what
                    rises = self._from_above.get((hand, comes))
                    spans.append((t, of_, {j: plain[t][j] for j in joints}, rises))
                    lie |= {(of_, hand): there for (h, at), (thing, there) in self._taken_at.items() if h == hand and at == comes and thing is of_}
                    if comes < t and all(j in plain[comes] for j in joints):  # and open, as it comes to it
                        ahead = ahead or self._foresees(plain, start, through)
                        opens = {j: plain[comes][j] if rises is None else v + .5 * (plain[comes][j] - v) for j, v in (rises[0] if rises else plain[comes]).items() if j in joints}
                        plain[comes] |= opens | (self._lies_on(of_, shape, opens, ahead.hands(hand, [late(hand, comes)], lie)[0]) or {})
            for n, (begins, of, held, rises) in enumerate(spans):
                goes = [late(h, t) for t, h, what in takes if t > begins - 1e-6 and (h == hand and (what is None or holding.holding(what.of) is not of) or h != hand and what is not None and holding.holding(what.of) is of)]
                ends = min([*goes, *(b for b, *_ in spans[n + 1:n + 2])], default=math.inf)
                own = sorted({min(max(late(hand, t), begins), ends) for t in plain if begins < t < ends} | {begins} | ({ends} if ends < math.inf else set()))
                ahead = self._foresees(plain, start, through)
                at = ahead.hands(hand, own, lie)
                sits, moves = sorted({s: np.asarray(v, float) for s, what, v in self._sits.get(hand, ()) if what is of and begins - 1.0 < s <= ends + 1e-6}.items(), key=lambda e: e[0]) if rises else [], []
                low = [M[:3, 3] for M in ahead.hands(hand, low, lie)] if (low := [s for s, v in sits if not v.any()]) else []  # where it has it as it came on it
                lies = [rises[0] if any(np.linalg.norm(M[:3, 3] - p) < CLEAR[1] * long for p in low) else self._lies_on(of, shape, held, M) for M in at]
                if rises:
                    if len(own) == 1 and lies[0] is None:  # a pose that is set
                        plain[own[0]] |= held
                    it._goes_up |= {by(rises[0]): rises, by(rises[1]): rises}
                it._in_air |= {by(x): held for x in lies if x is not None}  # an act that begins there knows it by that, whatever else was planned
                for (a, A, x), (b, B, y) in zip(z := list(zip(own, at, lies)), z[1:]):
                    if x is None and y is None or b - a < .05:
                        continue
                    some = np.linspace(a, b, max(int((b - a) * 24), 8))
                    ways = ahead.hands(hand, some, lie)[:, :3, 3]
                    left, still = (np.linalg.norm(ways - M[:3, 3], axis=1) / long for M in (A, B))
                    out, back = (left > CLEAR[1]).argmax() if x is not None else 0, len(some) - 1 - (still[::-1] > CLEAR[1]).argmax() if y is not None else len(some) - 1
                    room = (b - a) * (.5 if x is not None and y is not None else .9)
                    done, starts_ = float(some[out]), float(some[back])  # by when they have closed, and from when they come open again
                    if x is not None and (left > CLEAR[1]).any():
                        done = max(done, min(float(some[(left > CLEAR[0]).argmax()]) + GATHERS, a + room))
                    if y is not None:
                        starts_ = min(starts_, max(float(some[len(some) - 1 - (still[::-1] > CLEAR[0]).argmax()]) - GATHERS, b - room))
                    if x is not None:
                        if not (left > CLEAR[1]).any():
                            continue
                        plain[a] = {**plain.get(a, {}), **x}
                        off = min(float(some[(left > CLEAR[0]).argmax()]), done - .1)
                        if off > a:
                            plain[off] = {**plain.get(off, {}), **x}
                        moves.append((max(off, a), done))
                        plain |= {t: {k: v for k, v in plain[t].items() if k not in held} for t in plain if a < t < off}
                    if out <= back:
                        for t in {done if x is not None else None, starts_ if y is not None else None} - {None}:
                            plain[t] = {**plain.get(t, {}), **held}
                    if y is not None:
                        on = max(float(some[len(some) - 1 - (still[::-1] > CLEAR[0]).argmax()]), starts_ + .1)
                        if on < b:
                            plain[on] = {**plain.get(on, {}), **y}
                        moves.append((starts_, min(on, b)))
                        plain |= {t: {k: v for k, v in plain[t].items() if k not in held} for t in plain if on < t < b}
                for t, x in zip(own, lies):
                    if x is not None:
                        plain[t] = {**plain.get(t, {}), **x}
                rows = [(0.0, sits[0][1])] if sits else []
                for (a, was), (b, to) in zip(sits, sits[1:]):  # it goes up in the hand as its fingers close under it
                    if np.allclose(was, to):
                        continue
                    its = [(p, q) for p, q in moves if a - 1e-6 <= p and q <= b + 1e-6]
                    p, q = its[0 if to.any() else -1] if its else (min(a + .1, .5 * (a + b)), min(a + .4, b)) if to.any() else (max(b - .4, a), max(b - .1, .5 * (a + b)))
                    rows += [(p, was), (q, to)]
                for i in range(3) if len(rows) > 1 else ():
                    times, values = (np.array(v, float) for v in zip(*((s, v[i]) for s, v in rows)))
                    slides["holds", (of, of.number(it, hand), holding.SLID, i)] = Way(times, values, np.zeros(len(times)))
        return slides

    def _lies_on(self, of, shape, held: dict, M) -> dict | None:
        """The joints of a hand that is there in the scene, `M`, and holds a thing so, as what is near leaves them; None where nothing is in their way."""
        size = float(np.linalg.norm(self._stands_at()[0][:, 0]))
        long = float(np.linalg.norm(shape.knuckles - shape.wrist))
        beside = self._beside(of.thing(), lambda p: p, M[:3, 3] + size * M[:3, :3] @ ((shape.knuckles - shape.wrist) @ shape.frame), 1.6 * size * long, True)
        if beside is None:
            return None
        hand = next(iter(held))[0]
        less = lambda f, k: HANDS["flat"][f][k]  # noqa: E731
        angles = {f: np.array([held[hand, ("joint", f, k)] + less(f, k) for k in range(len(bones))]) for f, bones in shape.bones.items()}
        tris = np.round((beside - M[:3, 3]) @ M[:3, :3] / size, 6)

        def make():
            field = skin.Field(tris, (hand_ := self.plain.hand(shape.side)).inside.mean(0), 2.2 * long, seen_from=(0.0, 0.0, 0.0))
            if not len(field.near):
                return None
            out, wide, _ = grasp.cleared(grasp.Task(None, np.zeros(3), np.zeros(3), np.zeros(3), beside=field), grasp.Rows(np.zeros((1, 3)), np.eye(3)[None]), hand_, {f: a[None] for f, a in angles.items()})
            return {f: a[0].tolist() for f, a in out.items()} if max(float(w[0]) for w in wide.values()) > .02 else None

        got = _kept("clear", (self.plain.file.key, shape.side, hashlib.sha256(tris.tobytes()).hexdigest(), [(f, np.round(a, 6).tolist()) for f, a in angles.items()]), make, GRIPS)
        return None if got is None else {(hand, ("joint", f, k)): float(v - less(f, k)) for f, row in got.items() for k, v in enumerate(row)}

    # Holding out what it has to somebody (`{"gives": boy}`).
    def _holds_out(self, plain, takes, start, when) -> None:
        """Has a hand that gives be where the other can take it: `_out_to`, `{(the hand, the second): to whom}`."""
        self._out_to, has = {}, dict(self._in_hands(start, when))
        for t in sorted(plain):
            says = plain[t]
            has |= {hand: None if what is None else holding.holding(what.of) for at, hand, what in takes if at == t}
            for c in [c for c in says if isinstance(c[1], tuple) and c[1][0] == "gives"]:
                hand, (_, to, by) = c
                says.pop(c)
                if has.get(hand) is None:
                    raise ValueError(f"{hand}: at {t:g} s it gives, and it has nothing: have it take a thing first, `\"holds\": cup`")
                self._out_to[hand, t] = to.of.figure if isinstance(to.of, Part) else to.of
                with self._as_at(t):
                    says |= {(hand, ("on", Goal(self._between(hand, to, has[hand], by, t, self._borne(plain, t)), hand))): 1.0}

    def _borne(self, plain, t: float):
        """How its rig stands by a second of the act but for its hands and its looks: as at this line of the script, with what the poses until then say of its hips, its chest and its head."""
        says = {c: v for u in sorted(plain) if u <= t for c, v in plain[u].items() if isinstance(c[1], str) and c[0] not in (*self._controls.hands, *self.plain.chains)}
        return self._state_there(False, says) if says else self._state_now()

    def _between(self, hand: str, to: Follows, of, by, t: float, S) -> tuple:
        """Where a hand, of a figure whose rig stands as `S`, holds a thing out to somebody at a second of the act, in the scene, as both then stand: so far from either that this one's arm is stretched and the other one's elbow is bent, as
        `people.PASSES` has it. The nearer they stand, the lower that is under their shoulders, and before the two where they stand side by side; but no lower than elbows, so of two who stand close both bend theirs. Below both faces, and over what stands there."""
        who = getattr(to.of, "figure", to.of)
        A, b = self._stands_at()
        size = float(np.linalg.norm(A[:, 0]))
        by = A @ np.asarray(by, float)  # as of every place a hand is put to
        goes = lambda f, A: T.unit((A @ (0.0, -1.0, 0.0) * (1, 1, 0))[None])[0]  # noqa: E731  the way that it faces
        if hand in self.plain.chains:
            mine, long = A @ S.matrix(self.plain.chains[hand].limb.bones[0])[0, :3, 3] + b, .8 * size * self.plain.chains[hand].long
        elif hand not in self._controls.hands or (arm := self.plain.arm_at(S, hand.split(" ")[0])) is None:
            return tuple(float(v) for v in np.asarray(to.now(), float) + by)
        else:
            mine, long = A @ arm[0] + b, size * (arm[1] + arm[2])
        faces, theirs, reach = [p[2] - r for p, r in self._heads()], None, 0.0
        if isinstance(who, Figure) and who is not self._itself:
            other, W, c = who.plain, *who._stands_at()
            T_, s = who._state_now(), float(np.linalg.norm(W[:, 0]))
            arms_ = [a for side in ("left", "right") if (a := other.arm_at(T_, side)) is not None] if {"arm", "hand", "chest"} <= set(other.card.body) else []
            if arms_:
                shoulders = [W @ a[0] + c for a in arms_]
                k = int(np.argmin([np.linalg.norm(p - mine) for p in shoulders]))
                theirs, reach = .5 * (shoulders[k] + shoulders[1 - k]) if len(shoulders) > 1 else shoulders[k], s * (arms_[k][1] + arms_[k][2])
        if self.plain._room is not None:
            last, middle, half = self.plain._room
            faces.append(float((A @ self.plain._goes(S, last, middle)[0] + b)[2]) - size * float(min(half)))
        if theirs is None:  # to what has no hands
            theirs = np.asarray(to.now(), float)
            way = (theirs - mine) * (1, 1, 0)
            far = float(np.linalg.norm(way))
            p = mine + way * min(.8 * far, .75 * long) / max(far, 1e-9)
            p[2] = theirs[2]
        else:
            way = (theirs - mine) * (1, 1, 0)
            far = float(np.linalg.norm(way))
            way = way / max(far, 1e-9)
            before = goes(self, A) + goes(who, W)
            before = before - before @ way * way  # before the two of them, as much as they stand side by side
            much = min(float(np.linalg.norm(before)) / 2, 1.0)
            out, comes, most = ((c + PALM) * n for c, n in ((people.PASSES["gives"], long), (sum(people.PASSES["takes"]) / 2, reach), (.95, reach)))
            if (short := far - out - most) > 0:  # further apart than two arms are long: each of them comes half of the rest
                if short > .3 * long:
                    warnings.warn(ReachWarning(f"{self._itself!r} holds something out at {t:g} s to one who stands {short:.2g} further off than both their arms reach, so both bend far for it: have them stand that much nearer"), stacklevel=2)
            along, off = _apart_by(far, out, comes, LOW * min(long, reach))
            along = max(along, far - most) - max(short, 0.0) / 2
            aside = off * much * before / max(float(np.linalg.norm(before)), 1e-9)
            p = mine + along * way + aside
            p[2] = mine[2] + (theirs[2] - mine[2]) * min(along / max(far, 1e-9), 1.0) - max(off * (1 - .4 * much), .2 * min(long, reach)) if hand not in self.plain.chains else theirs[2] - .30 * reach
        tris = skin.of(of.thing())
        half = .06 * long if tris is None else float(np.linalg.norm(np.ptp(tris.reshape(-1, 3), 0))) / 2
        p[2] = min([p[2], *(low - half for low in faces if low > mine[2] - long)])
        for _ in range(12):  # over a table that is there
            near = [t for _, t in self._others(of.thing()) if np.linalg.norm(skin.nearest(t, p) - p, axis=1).min() < half + .04 * long]
            if not near:
                break
            p[2] += .05 * long
        return tuple(float(v) for v in p + by)

    def _left_to(self, to, of) -> np.ndarray | None:
        """Where on a thing somebody has a hand best who is given it, from the thing's middle and as it lies by itself (`usual.place_for`); None of one without hands, and of what has no skin."""
        who = getattr(to, "figure", to)

        def there():
            if not isinstance(who, Figure) or not who._controls.hands or (tris := skin.of(of.thing())) is None:
                return None
            shape = who.plain.hand(who._controls.hands[0].split(" ")[0])
            if shape is None or not len(usual.kinds(shape)):
                return None
            size, weight = float(np.linalg.norm(who._stands_at()[0][:, 0])), skin.weight(tris)
            own, heavy = np.round((tris - weight[0]) / size, 7), round(float(np.clip(.6 * weight[1] / (size * grasp._long(shape)) ** 3, .15, 1.5)), 6)
            got = _kept("place", (who.plain.file.key, hashlib.sha256(own.tobytes()).hexdigest(), heavy), lambda: usual.place_for(shape, own, np.zeros(3), (0.0, 0.0, -1.0), heavy), GRIPS)
            return None if got is None else np.asarray(holding.moved(holding.back(of.now()), tuple((weight[0] + size * got).tolist())), float) - of.middle()

        return once((id(of), "left to", id(who)), there)

    def _sets_down(self, plain, takes, start, when) -> None:
        """What a hand lets go of stands on what is there: a place that is a little too high or too low for it to stand is mended, as `by` of the pose that brings it there. It stands as it stood where it was taken from, so far under its
        middle (`Held.under`); on a thing, a table or a saucer, that is on top of it. One that is let go in the air higher than that stays there: it is to fall."""
        c, since = self._controls, dict.fromkeys((h for h, of in self._in_hands(start, when).items() if of is not None), -1.0)
        has, hands = dict(self._in_hands(start, when)), {*c.hands, *self.plain.chains}
        for t, hand, what in takes:
            of, has[hand] = has.get(hand), None if what is None else holding.holding(what.of)
            if what is not None:
                since[hand] = t
                if of is not has[hand] and not any(o is has[hand] for h, o in has.items() if h != hand) and not (has[hand].hands and has[hand].who_now()) and (tris := skin.of(what.of)) is not None:
                    has[hand].under = tris.reshape(-1, 3) - np.asarray(goal_now(Goal(what.of)), float)
                continue
            brings = next((u for u in sorted(plain, reverse=True) if u <= t and any(k[0] == hand and isinstance(k[1], tuple) and k[1][0] in ("on", "tip", "aims") for k in plain[u])), None)
            if of is None or getattr(of, "under", None) is None or hand not in hands or brings is None or {(hand, t), (hand, brings)} & self._out_to.keys():
                continue
            if any(o is of and h != hand and since[hand] < since.get(h, -1.0) for h, o in has.items()) or any(since[hand] < u <= t for u in self._by_others(of, when)):
                continue  # another hand has it by now
            says = plain[brings]
            goal = next((k[1][1] for k, v in says.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == "on" and v > .5), None)
            if goal is None or isinstance(goal.at, str) or any(k[0] == hand and isinstance(k[1], tuple) and k[1][0] in ("tip", "aims") for k in says):
                continue
            on = goal.at.of if isinstance(goal.at, Follows) else None
            if on is not None and (not hasattr(on, "get_center") or isinstance(on, Part) or holding.held(on) is of):
                continue
            with self._as_at(brings):
                A = self._stands_at()[0]
            said, arm = [says.get((hand, ("by", goal, i))) for i in range(3)], float(np.linalg.norm(A[:, 0])) * self._arm_reach(hand)
            at, half = np.asarray(goal_now(goal), float) + A @ [v or 0.0 for v in said], -float(of.under[:, 2].min())
            foot = of.under[of.under[:, 2] < -half + .1 * (float(np.ptp(of.under[:, 2])) + 1e-9)][:, :2]
            foot = foot[:: max(1, len(foot) // 48)]
            spots, bottom = at[:2] + np.concatenate([foot, .7 * foot]), at[2] - half
            if on is not None and said[2] is None and (tris := skin.of(on)) is not None:  # on top of that thing, wherever that is by then
                top = skin.top_under(tris, spots, math.inf)
            else:
                near = [z for tris in ([skin.of(on)] if on is not None else [tris for _, tris in self._others(of.thing())]) if tris is not None and (z := skin.top_under(tris, spots, bottom + max(half, .12 * arm))) is not None]
                top = max(near, default=None)
                top = None if top is None or bottom - top > .15 * arm else top
            if top is not None:
                goes = np.linalg.solve(A, (0.0, 0.0, top - bottom))  # as the figure's own ways are, which may lie or lean
                says |= {(hand, ("by", goal, i)): (v or 0.0) + float(goes[i]) for i, v in enumerate(said)}
                says |= {k: 0.0 for k in says if k[0] == hand and isinstance(k[1], tuple) and k[1][:2] == ("half", goal)}

    def _arm_reach(self, hand) -> float:
        """How long an arm or another limb is, in the figure's own space."""
        F = self.plain
        if hand in F.chains:
            return float(F.chains[hand].long)
        top, end = (F.rig.bones[F.card.side(F.card.body[k], hand.split(" ")[0])]["rest"][:3, 3] for k in ("arm", "hand"))
        return float(np.linalg.norm(end - top))

    def _uses(self, plain, takes) -> None:
        """Takes out of poses what of a thing that a hand has is put at places, and which way that then looks: `_tips`, `{(the hand, the second): (a place on it or None, the way or
        None)}`. `_put`: which of those were of something that it had. `_rid`: the poses in which a hand puts down what it has."""
        self._tips, self._put, self._round_rim, self._rid = {}, set(), {}, {(hand, t) for t, hand, what in takes if what is None}
        for t, says in plain.items():
            for hand in dict.fromkeys(c[0] for c in says if isinstance(c[1], tuple) and c[1][0] in ("tip", "aims")):
                tip = [c[1][1] for c in list(says) if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "tip" and says.pop(c)]
                way = [says.pop((hand, ("aims", i))) for i in range(3) if (hand, ("aims", i)) in says]
                self._tips[hand, t] = tip[0] if tip else None, np.array(way, float) * (1, -1, 1) if way else None
        self._at_mouth = {(hand, t) for hand, t in self._tips if any(c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5 and _is_mouth(c[1][1]) for c, v in plain[t].items())}
        self._winds = {}
        for hand, t in [(c[0], t) for t in sorted(plain) for c in plain[t] if c[1] == ("hits",)]:
            tip, way = self._tips.get((hand, t), (None, None))
            if tip is None or way is None:
                continue
            others = [u for u in sorted(plain) if any(c[0] == hand for c in plain[u])]
            then, springs = others[others.index(t) + 1:][:2], lambda u: any(c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and c[1][1].springs for c in plain[u])  # noqa: B023
            then = [(then[0], SPRUNG), *((u, LIFTED) for u in then[1:])] if then and springs(then[0]) else [(u, LIFTED) for u in then[:1]]
            for u, much in (*((u, WINDS) for u in others[:others.index(t)][-1:]), *then):
                on = any(c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" for c in plain[u])
                if any(u == at and h == hand for at, h, _ in takes) or self._turns(plain[u], hand) or much != WINDS and (not on or springs(u) != (much == SPRUNG)) or self._tips.get((hand, u), (None, None))[1] is not None:
                    continue  # it says so itself
                self._winds[hand, u] = tip, _wound_up(T.unit(way[None])[0], much * min(.3 + .7 * float(plain[t][hand, ("hits",)]), 1.0))

    @staticmethod
    def _turns(says, hand: str) -> bool:
        """Whether a pose says itself how a hand is turned, or has it hit something."""
        return any(c[0] == hand and (c[1] in ("turn", "nod", "tilt", ("hits",)) or isinstance(c[1], tuple) and c[1][0] in ("fingers", "palm", "gives") or c[1] in (("with", "wrist"), ("with", "palm"))) for c in says)

    def _way_there(self, hand: str, t: float) -> tuple:
        """What of a thing is put at a place in a pose, which way that looks, by what place on it that is told, and whether it is only drawn back to hit: `(a place on it or None, a way or None, a place on it or None, whether)`."""
        tip, way = self._tips.get((hand, t), (None, None))
        if (wound := self._winds.get((hand, t))) is not None:
            return tip, wound[1], wound[0], True
        return tip, way, tip, False

    def _all_used(self) -> None:
        for hand, t in self._tips:
            if (hand, t) not in self._put:
                raise ValueError(f"{hand}: `with` a place on a thing, and `aims`, are said of what a hand has, and at {t:g} s it has nothing yet: say them in a pose after the one that takes it")

    def _tip_of(self, of, tip) -> np.ndarray:
        """Where on a thing a place is that was told, from the thing's middle and as that lies by itself."""
        if isinstance(tip.at, Follows) and hasattr(tip.at.of, "get_center") and holding.held(tip.at.of) is of:
            p = of.middle(tip.at.of)
        elif isinstance(tip.at, str):
            raise ValueError(f"what of a thing is put at a place is a point of the scene on it, or a part of it, not {tip.at!r}")
        else:
            p = holding.on_it(of, tip.lay, goal_now(tip))
        return np.asarray(p, float) - of.middle()

    def _tips_at(self, hand: str, t: float, of, tip) -> np.ndarray:
        """The places on a thing (`_tip_of`) that would do as well for one that a pose at `t` puts somewhere, n x 3 with that one first: at a mouth any of a round rim."""
        own = self._tip_of(of, tip)
        if (hand, t) not in self._at_mouth or (tris := skin.of(of.thing())) is None:
            return own[None]
        back, middle = holding.back(of.now()), of.middle()

        def there():
            o, *to = (np.array(holding.moved(back, p), float) for p in ((0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)))
            return skin.rim_round(tris @ (np.stack(to) - o) + o - middle, own)

        return once((id(of), "rim", tuple(np.round(own, 6))), there)

    @staticmethod
    def _weight_of(of) -> np.ndarray:
        """Where the weight of a thing is, from its middle and as it lies by itself: what looks a way does so from there, a mug whatever handle it has."""
        def there():
            tris = skin.of(of.thing())
            return np.zeros(3) if tris is None else np.asarray(holding.moved(holding.back(of.now()), tuple(skin.weight(tris)[0])), float) - of.middle()

        return once((id(of), "weight"), there)

    def _looks_from(self, of, tip) -> np.ndarray:
        """From where on a thing a place on it looks out (`aims`), both from its middle and as it lies by itself: on a flat side of it, a hammer's face, straight out of that; anywhere else, a pen's point, a cup's rim, from its weight."""
        def there():
            weight, tris = self._weight_of(of), skin.of(of.thing())
            size = float(np.linalg.norm(tip - weight))
            if tris is None or size < 1e-9:
                return weight
            back, middle = holding.back(of.now()), of.middle()
            o, *to = (np.array(holding.moved(back, p), float) for p in ((0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)))
            own = tris @ (np.stack(to) - o) + o - middle
            if (out := skin.side_of(own, tip)) is None or abs(float(out @ (tip - weight))) < 2e-3 * float(np.ptp(own.reshape(-1, 3), 0).max()):  # of a sheet both sides look
                return weight
            return tip - size * out * np.sign(out @ (tip - weight))

        return once((id(of), "looks from", tuple(np.round(tip, 6))), there)

    def _ways_round(self, of, tip, way, again: bool) -> tuple:
        """The turns about the line that is aimed, by which what looks a `way` with a place on it (`tip`) still does; what each costs besides how the hand then is; and how much it counts that the
        thing doesn't stand as it stood: nothing of a pen, whose line is its own."""
        def shows():
            tris = skin.of(of.thing())
            at, to = (np.asarray(holding.moved(of.now(), tuple(float(v) for v in of.middle() + p)), float) for p in (self._looks_from(of, tip), tip))
            return 0.0 if tris is None or not np.linalg.norm(to - at) > 1e-9 else skin.round_about(tris, at, to - at)

        by = np.linspace(0, 2 * np.pi, grasp.ROLLED, endpoint=False)
        return T.from_axis(np.tile(T.unit(np.asarray(way, float)[None]), (len(by), 1)), by), grasp.ROLLS_ROUND[0] * (by > 0) + grasp.ROLLS_ROUND[1] * again * (1 - np.cos(by)), grasp.STANDS * once((id(of), "round", tuple(np.round(tip, 6))), shows)

    def _round_up(self) -> tuple:
        """The same (`_ways_round`) of what is carried and nobody aims: it may be turned about what is up, and stands as it stood."""
        up = T.unit(np.linalg.solve(self._stands_at()[0], (0.0, 0.0, 1.0))[None])
        by = np.linspace(0, 2 * np.pi, grasp.ROLLED, endpoint=False)
        return T.from_axis(np.tile(up, (len(by), 1)), by), grasp.CARRIED_ROUND[0] * (by > 0) + grasp.CARRIED_ROUND[1] * (1 - np.cos(by)), 0.0

    def _arm_there(self, hand: str, shape, S, to) -> tuple | None:
        """The arm of a hand in a rig that stands so, with the hand near a place: where its shoulder is, which way its elbow usually goes out, how long its two parts are, what it keeps out of and between which faces and
        the camera it does, and where its chest has its back (`arms.Places`), all in the figure's own space. Of a limb of many bones its last one before the hand, from where it comes however the hand is turned."""
        F, to = self.plain, np.asarray(to, float)
        if hand not in F.wrists:
            if (arm := F.arm_at(S, shape.side, to)) is None:
                return None
            shoulder, upper, lower, out, head, room = arm
            balls = [(p, min(r, float(np.linalg.norm(to - p)) - .5 * grasp._long(shape))) for p, r in F.trunk_at(S, shape.side)] + [(head, room)] * (room > 0)  # a hand that goes to its chest goes there, and the arm stays out of the rest
            balls = [(p, r) for p, r in balls if r > 0]
        else:
            shoulder, upper, lower, out, head, room, balls = S.matrix(F.chains[hand].limb.bones[-2])[0, :3, 3], 0.0, 0.0, np.zeros(3), np.zeros(3), 0.0, []
        A, b = self._stands_at()
        size, inv = float(np.linalg.norm(A[:, 0])), np.linalg.inv(A)
        heads = [(inv @ (p - b), r / size) for p, r in self._heads()]
        heads = [(p, r) for p, r in heads if np.linalg.norm(p - to) < 1.5 * (upper + lower if hand not in F.wrists else F.chains[hand].long)]
        balls += [(p, 1.15 * r) for p, r in heads if np.linalg.norm(to - p) > 1.3 * r]  # a hand that goes to a face goes there
        lines = []
        if (camera := once((self._itself, "camera"), lambda: _camera_now(self._itself))) is not None:
            camera = inv @ (camera - b)
            lines = [(p, T.unit((camera - p)[None])[0], .7 * r) for p, r in [(head, room)] * (room > 0) + heads]
        return shoulder, out, (upper, lower), np.array([[*p, r] for p, r in balls]).reshape(-1, 4), np.array([[*p, *w, r] for p, w, r in lines]).reshape(-1, 7), np.zeros(3) if hand in F.wrists else F.back_at(S)

    def _heads(self) -> list:
        """Where the heads of the other figures on the stage are at this line of the script, and how much room each takes: `[(where, how much)]`."""
        def there(f):
            if not isinstance(f, Figure) or f is self._itself or f.plain._room is None:
                return None
            last, middle, half = f.plain._room
            A, b = f._stands_at()
            return A @ np.asarray(f.plain._goes(f._state_now(), last, middle)[0], float) + b, float(np.linalg.norm(A[:, 0])) * float(min(half))

        return [got for f in on_stage(self._itself.node) if isinstance(f, Figure) and (got := once((id(f), "head", id(self._itself)), functools.partial(there, f))) is not None]

    def _elbow_goes(self, hand: str, shape, S, wrist, turn, t) -> dict:
        """How a pose says to which side the elbow of a hand goes that is there and turned so, its axes the columns of `turn`, where that is another than usual (`arms.ease`); and that nobody told it
        that (`("eased",)`, `_elbows_home`)."""
        names = [(f"{shape.side} elbow", k) for k in "xyz"]
        if hand not in self._controls.hands or (arm := self._arm_there(hand, shape, S, wrist + turn @ (.65 * grasp._long(shape), 0, 0))) is None:
            return {}
        self._elbows.add((hand, t))
        shoulder, out, long, balls, lines, behind = arm
        up = T.unit(np.linalg.solve(self._stands_at()[0], (0.0, 0.0, 1.0))[None])[0]
        places = arms.Places.of([(shoulder, out, up, long, 0.0, 0.0, balls, lines, (0.0, 0.0, 0.0), behind)], 1.0 if shape.side == "left" else -1.0).about(wrist).turned(turn)
        before = max(((u, by) for (h, u), by in self._goes_round.items() if h == hand and u < t), default=(0.0, None))[1]
        by = float(arms.ease(places, grasp._long(shape), np.zeros((1, 3)), np.eye(3)[None], was=before)[1][0, 0])
        self._goes_round[hand, t] = by
        if abs(by) < .2:
            return {**dict.fromkeys(names, 0.0), (hand, ("eased",)): 0.0}
        d = T.unit((wrist - shoulder)[None])[0]
        out = T.unit((out - out @ d * d)[None])[0]
        chest = self.plain.card.body["chest"]
        about = S.matrix(chest)[0, :3, :3] @ np.asarray(self.plain.rig.bones[chest]["rest"], float)[:3, :3].T
        return {**dict(zip(names, ((about.T @ (out * math.cos(by) + np.cross(d, out) * math.sin(by))) * (1, -1, 1)).tolist())), (hand, ("eased",)): 1.0}

    def _elbow_told(self, hand: str, t: float, plain, start) -> bool:
        """Whether a pose up to then has told where the elbow of a hand goes: that lasts until one tells it otherwise."""
        names = [(f"{hand.split(' ')[0]} elbow", k) for k in "xyz"]
        last = max((u for u in plain if u <= t and any(n in plain[u] for n in names)), default=None)
        if last is None:
            return start.get((hand, ("eased",)), 0.0) < .5 and any(abs(start.get(n, 0.0)) > 1e-9 for n in names)
        return (hand, last) not in self._elbows

    def _elbows_along(self, plain, takes, start, steps, through, late, had) -> None:
        """Has the elbow of a hand that has hold of what another of its hands carries go where the arm has it easy wherever that is brought: it says nothing itself of where it then is."""
        F, c, it, ahead = self.plain, self._controls, self._itself, None
        on_ = lambda says, hand: next((k[1][1] for k, v in says.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == "on" and v > .5), None)  # noqa: E731
        carries = [(-1.0, hand, of) for hand, of in had.items()] + [(t, hand, None if what is None else holding.holding(what.of)) for t, hand, what in takes]
        for hand in c.hands:
            shape = F.hand(hand.split(" ")[0])
            if shape is None:
                continue
            own = [(-1.0, on_(start, hand)), *((t, on_(plain[t], hand)) for t in sorted(plain) if on_(plain[t], hand) is not None or (hand, ("off",)) in plain[t])]
            for (t, goal), (until, _) in zip(own, [*own[1:], (math.inf, None)]):
                of = holding.held(goal.at.of) if goal is not None and isinstance(goal.at, Follows) and hasattr(goal.at.of, "get_center") else None
                if of is None or self._elbow_told(hand, max(t, 0.0), plain, start):
                    continue
                for u in [u for u in sorted(plain) if t < u < until]:
                    who = max((e for e in carries if e[0] < u and (e[2] is of or any(h == e[1] and a < e[0] and o is of for a, h, o in carries))), key=lambda e: e[0], default=None)
                    if who is None or who[2] is not of or who[1] == hand or on_(plain[u], who[1]) is None:
                        continue
                    ahead, at = ahead or self._foresees(plain, start, through), late(who[1], u)
                    number = of.number(it, who[1])
                    told = lambda which: [float(steps[k](at)) if (k := ("holds", (of, number, which, i))) in steps else start.get(k, r) for i, r in enumerate(of.rest[which])]  # noqa: B023, E731
                    (p, q), slid = holding.pose(told(holding.IN)), told(holding.SLID)
                    there = holding.on(ahead.at(who[1], ahead.then(at)), (tuple(a + b for a, b in zip(p, slid)), q))
                    _, S, _ = ahead.then(at, {(of, hand): there})
                    name = F.card.side(F.card.body["hand"], shape.side)
                    M = S.matrix(name)[0]
                    turn = record._upright(M[None, :3, :3])[0][0] @ np.asarray(F.rig.bones[name]["rest"], float)[:3, :3].T @ shape.frame
                    plain[u] = {**self._elbow_goes(hand, shape, S, M[:3, 3], turn, u), **plain[u]}

    def _elbows_home(self, plain, start) -> None:
        """An elbow that went to a side by itself for a hand's place goes as it usually does when the hand is elsewhere, in a later act too; one that a pose has told stays as it was told."""
        for hand in self._controls.hands:
            names, mark = [(f"{hand.split(' ')[0]} elbow", k) for k in "xyz"], (hand, ("eased",))
            out = start.get(mark, 0.0) > .5
            for t in sorted(plain):
                says = plain[t]
                goals = [c[1] for c, v in says.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] in ("on", "off") and v]
                if (hand, t) in self._elbows:
                    out = says[mark] > .5
                elif out and (any(n in says for n in names) or goals and not any(g[0] == "on" and g[1].passes for g in goals)):
                    says |= {n: 0.0 for n in names if n not in says} | {mark: 0.0}
                    out = False

    def _together(self, plain, takes, start, when) -> list:
        """What its hands take that several of them have in one pose: one has it, the first or the one that had it, and the others have hold of it and go with it wherever that brings it."""
        self._shared, self._puts_on, has, out = {}, {}, dict(self._in_hands(start, when)), []
        by = {hand: g for (hand, w), v in start.items() if isinstance(w, tuple) and w[0] == "along" and v > .5 for g in [w[1]] if start.get((hand, ("on", g)), 0.0) > .5}  # who has hold of what
        for t in sorted(plain):
            says = plain[t]
            now_ = [(hand, None if what is None else holding.holding(what.of), what) for at, hand, what in takes if at == t and self._puts(hand)]
            had = dict(has)
            for hand, of, what in now_:
                whose = [h for h, o, _ in now_ if o is of] if of is not None else []
                with_ = next((h for h, o in had.items() if h != hand and hand in by and o is holding.held(by[hand].at.of)), None)  # the hand that has what this one has hold of
                if of is not None and hand in by and (with_ is None or holding.held(by[hand].at.of) is not of):  # it had hold of something else, or of this as of what stays: that hold is over
                    del by[hand]
                first = next((h for h in whose if has.get(h) is of), min(whose, key=self._controls.limbs.index)) if len(whose) > 1 else None
                if of is not None and (first is None or first == hand):
                    out.append((t, hand, what))
                    by.pop(hand, None)
                    has = {h: o for h, o in has.items() if o is not of} | {hand: of}
                    if first is not None:
                        self._shared |= {(h, t): of for h in whose}
                    continue
                if of is None and with_ is None:
                    out.append((t, hand, what))
                    has.pop(hand, None)
                    continue
                goal = next((c[1][1] for c, v in says.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), None)
                its = goal is not None and isinstance(goal.at, Follows) and hasattr(goal.at.of, "get_center") and holding.held(goal.at.of) is (of or had[with_])
                if hand in by and with_ is not None or not its:  # it goes where that brings the thing
                    for c in [c for c in says if c[0] == hand and not (isinstance(c[1], tuple) and c[1][0] in ("curl", "drawing"))]:
                        del says[c]
                if of is None:  # and opens there, behind the other's back or with it
                    out.append((t, hand, what))
                elif hand not in by:
                    if not its:
                        goal = Goal(what.of, on=hand)
                        says |= {(hand, ("on", goal)): 1.0} | {(hand, ("half", goal, i)): x for i, x in enumerate(goal.across() or ())}
                    by[hand] = goal
                    says |= {(hand, ("drawing", d)): float(d == "hold") for d in self._controls.drawings.get(hand, ())}
            for part, what in [(part, what) for at, part, what in takes if at == t and not self._puts(part)]:
                out.append((t, part, what))
                of = None if what is None else holding.holding(what.of)
                has = {h: o for h, o in has.items() if o is not of and h != part} | ({} if of is None else {part: of})
            for hand in [h for h in by if any(c[0] == h and isinstance(c[1], tuple) and (c[1][0] == "off" or c[1][0] == "on" and v > .5 and c[1][1] != by[h]) for c, v in says.items())]:
                del by[hand]
        return out

    def _puts_it_on(self, plain, takes, start) -> None:
        """Has the hand that has what a part of the figure is to have on (`{"head": {"wears": hat}}`) bring it there: where the pose says, else as it lay there before; what that never had on, and nobody says where it goes, is
        where the hand has it by then."""
        for t, part, what in takes:
            if what is None or self._puts(part):
                continue
            of, (who, _) = holding.holding(what.of), self._carried_by(part, what.of, t, {})
            if not who or any(c[0] == who and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5 for c, v in plain[t].items()):
                continue
            size, n = float(np.linalg.norm(self._stands_at()[0][:, 0])), of.number(self._itself, part)
            p, q = holding.pose([start.get(("holds", (of, n, holding.IN, i)), of.rest[holding.IN][i]) for i in range(7)])
            if any(what.by):
                off, q = np.array(what.by, float), (1.0, 0.0, 0.0, 0.0)
            elif max(start.get(("holds", (of, n, k, 0)), 0.0) for k in (holding.TOOK, holding.LEFT)) > 0:
                off = np.array(holding.moved((p, q), of.middle()), float) / size
            else:
                continue
            at = Follows(self._itself[part], tuple((self._stands_at()[0] @ off).tolist()))
            at.off = tuple(off.tolist())
            plain[t] |= {(who, ("on", Goal(at, on=who))): 1.0}
            self._puts_on[who, t] = part, q

    def _comes_along(self, plain, takes, start, when, late) -> None:
        """Has a hand that is on what it holds itself, where that was as it was taken, have it there before the body and not in the scene once the figure walks."""
        walks = [] if when is None or when.play is None else [w for w in self._itself._walks if w._during[0] == when.play]
        if not walks:
            return
        lasts = when.own(max(w._during[1] + float(w.length[1] if w.length[0] == "fixed" else w.seconds) for w in walks))
        for hand in self._controls.hands:
            of = self._in_hands(start, when).get(hand)
            had = [(-1.0, of, next((c[1][1] for c, v in start.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), None))] if of is not None else []
            for t, h, what in takes:
                if h == hand and what is not None:
                    had.append((t, holding.holding(what.of), next((c[1][1] for c, v in plain[t].items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v), None)))
            for t, of, goal in had:
                if goal is None or not isinstance(goal.at, Follows) or not hasattr(goal.at.of, "get_center") or holding.held(goal.at.of) is not of:
                    continue
                comes = late(hand, t) if t > 0 else 0.0
                until = min([lasts, *(u for u in plain if u > t and any(c[0] == hand for c in plain[u]))])
                size, first = self._stands_then(comes)
                moved = next((s for s in np.arange(comes, until, .05) if np.linalg.norm(self._stands_then(s)[1] - first) + np.linalg.norm(self._stands_then(s)[0] - size) > .01 * np.linalg.norm(size[:, 0])), None)
                if moved is None:
                    continue
                at = max(float(moved) - .1, comes + .02)
                hip = Goal(f"{hand.split(' ')[0]} hip", hand)
                by = np.asarray(self._place_here(goal, comes), float) - self._place_here(hip, comes)
                plain[at] = {**plain.get(at, {}), (hand, ("on", hip)): 1.0, **{(hand, ("by", hip, i)): float(v) for i, v in enumerate(by)}}

    def _has_by(self, t, thing) -> bool:
        """Whether a hand has a thing at a pose of this act, whoever's: as its takes until then leave it, or as it is at the act's line."""
        its = holding.held(thing) if hasattr(thing, "get_center") else None
        last = {h: what for u, h, what in sorted(self._all_takes, key=lambda e: e[0]) if u <= t}
        if any(what is not None and holding.holding(what.of) is holding.holding(thing) for what in last.values()):
            return True
        who = its is not None and its.hands and its.in_hand()
        return bool(who) and not (its.hands[who - 1][0]() is self._itself and its.hands[who - 1][1] in last)

    def _carried_by(self, hand, thing, t, plain) -> tuple:
        """Which other hand of its own has at a pose what this one takes hold of, and until when both have it so; `(None, t)` if none has."""
        of = holding.held(thing) if hasattr(thing, "get_center") else None
        of = of or next((holding.holding(what.of) for _, _, what in self._all_takes if what is not None and what.of is thing), None)
        takes = [(-1.0, h, o) for h, o in self._in_hands(self._began, self._when).items()] + [(u, h, None if what is None else holding.holding(what.of)) for u, h, what in self._all_takes] + [(u, "", of) for u in (self._by_others(of, self._when) if of is not None else ())]
        last = {h: (u, o) for u, h, o in sorted(takes, key=lambda e: e[0]) if u <= t}
        who = max((h for h, (u, o) in last.items() if of is not None and o is of and h != hand and (not h or self._puts(h))), key=lambda h: last[h][0], default=None)
        if not who:  # or somebody else's
            return None, t
        goes = [u for u, says in plain.items() if u > t and any(c[0] == hand and (c[1] == ("off",) or isinstance(c[1], tuple) and c[1][0] == "on" and v) for c, v in says.items())]
        return who, min([*goes, *(u for u, h, o in takes if u > t and (h == who or o is of))], default=math.inf)

    def _taken_from(self, hand, takes, late, start, when) -> list:
        """When other hands take things, its own and those of other figures in the same play: `[(the thing's `holding`, the second)]`."""
        out = [(holding.holding(what.of), late(h, t)) for t, h, what in takes if h != hand and what is not None]
        for of in dict.fromkeys([*self._in_hands(start, when).values(), *(holding.holding(what.of) for _, h, what in takes if h == hand and what is not None)]):
            out += [(of, t) for t in self._by_others(of, when)]
        return out

    def _fit(self, hand, shape, t, *more, late, there=None, giver=None) -> tuple | None:
        with self._as_at(late(hand, t)):
            return self._fit_then(hand, shape, t, *more, late, there, giver)

    def _fit_then(self, hand, shape, t, takes, got, again, has, start, plain, through, fitted, until, late, there, giver) -> tuple | None:
        """How a hand is that a pose at `t` has take or touch a thing, and as it comes to it (`grasp.py`): its fingers' joints, and where in it the thing sits; None
        where it isn't fitted to one. `("fitted",)` says of a hand that it is. `there`: how the thing is moved by then, which another hand has had, and `giver` the skin of that."""
        F, c, says = self.plain, self._controls, plain[t]
        self._from_above.pop((hand, t), None)
        of = lambda kind: {k[1][1]: v for k, v in says.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == kind}  # noqa: E731
        told, on = {d for d, v in of("drawing").items() if v}, next((g for g, v in of("on").items() if v), None)
        told -= {"relaxed"} if len(told) > 1 else set()  # what half a word leaves over
        if on is not None and isinstance(on.at, Meets):
            return on.at.joined.held(self._itself, hand) if says.get((hand, ("fitted",))) else None
        if of("curl") or says.get((hand, ("with", "wrist"))) or again and not told and not of("with"):  # it goes on having it as it did
            return None
        of_one = on is not None and isinstance(on.at, Follows) and hasattr(on.at.of, "get_center")  # and not at a point whose numbers go by values
        thing = takes.of if takes is not None else on.at.of if of_one else None
        if takes is None and has is None and not got and isinstance(thing, Part) and thing.figure._itself is not self._itself and hand in c.hands and told <= {"relaxed", "flat"} and not again and not any(says.get((hand, ("with", w)), 0.0) > .5 for w in ("fingers", "pinch")) and not any((hand, (w, 0)) in says for w in ("fingers", "palm")):
            return self._lies_on_somebody(hand, shape, on, thing, says, self._foresees(plain, start, through).then(late(hand, t), {}), any(says.get((hand, ("by", on, i))) for i in range(3)))
        pinches = says.get((hand, ("with", "pinch")), 0.0) > .5 or "pinch" in told
        lies = bool(told) and told <= {"flat", "open"} and not pinches and not says.get((hand, ("with", "fingers")))  # on a hand that is held so whatever is in it
        if thing is None or pinches and "thumb" not in shape.bones or not (lies or (told <= {"pinch"} if pinches else told <= {"hold"} and (got or told))):
            return None
        A, b = self._stands_at()
        long = float(np.linalg.norm(shape.knuckles - shape.wrist))
        chain, was, ahead = F.chains.get(hand), None, self._foresees(plain, start, through)
        clings = takes is None and "hold" in told and of_one  # it has hold of what it doesn't carry
        limb = None
        if clings and hand in c.hands and isinstance(thing, Part) and thing.figure._itself.plain.limb_round(thing.name) is not None:  # round somebody's wrist, or its own
            who_, S = thing.figure._itself, None
            if who_ is self._itself:
                S = ahead.then(late(hand, t), {})[1]
                part_, far = F.by_its_hand(thing.name) or (thing.name, np.zeros(3))
                mine = S.matrix((its := self._goes_with(part_))[0])[0] @ its[1][0]  # as the program has it: by the hand that it goes with
            limb = who_._limb_there(thing, S or who_._state_now(thing.still != "built" and thing.still), 2.2 * long * float(np.linalg.norm(A[:, 0])))
            says |= self._goes_round_it(hand, limb, says, ahead.then(late(hand, t), {})[1])
        tris = limb[0] if limb is not None else thing.figure._itself._skin_round(thing, 5 * long * float(np.linalg.norm(A[:, 0]))) if isinstance(thing, Part) else skin.of(thing)
        if tris is None:
            if (half := Goal(thing).across()) is None or not any(half):
                return None
            tris = skin.of_box(half) + goal_now(Goal(thing))
        by_then, there_ = {}, there
        if there is not None:
            whole = holding.holding(thing)
            p, q = holding.on(there, holding.back(whole.now()))
            tris, by_then = tris @ T.from_quat(np.asarray(q, float)[None])[0].T + np.asarray(p, float), {(whole, hand): there}
        own = lambda p: (np.asarray(p, float) - b) @ np.linalg.inv(A).T  # noqa: E731
        goal = on if on is not None and isinstance(on.at, Follows) else None
        there = own(limb[2] + np.asarray(self._goal_now(goal, by_then), float) - who_._part_now(thing.name, thing.still) if who_ is not self._itself else A @ (mine[:3, 3] + mine[:3, :3] @ (far + np.asarray(getattr(goal.at, "off", (0.0, 0.0, 0.0)), float))) + b) if limb is not None else own(self._goal_now(goal or Goal(thing), by_then) if goal is not None or there is None else holding.moved(there, whole.middle()))
        stays = clings and (hand, t) not in self._shared and thing not in self._shared.values() and not self._has_by(t, thing)
        ways = ("pinch",) if pinches else ("palm",) if told or says.get((hand, ("with", "palm")), 0.0) > .5 else grasp.WAYS
        free = 0.0 if lies or chain is not None and hand not in F.wrists or on is None else grasp.HELD_SO if any((hand, (w, 0)) in says for w in ("fingers", "palm")) else 1.0
        leans = {(hand, ("leans", i)): 0.0 for i in range(3)} if hand in c.hands else {}
        says |= leans
        (weight, room), down = skin.weight(own(tris)), np.linalg.solve(A, (0.0, 0.0, -1.0))
        heavy = float(np.clip(.6 * room / long ** 3, .15, 1.5))
        if stays:  # it bears the hand
            weight, down, heavy = there, -down, .5
        away = .5 if goal is not None and (goal.at.of is not thing or any(v for k, v in says.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == "by")) else .15  # it is told where
        away = STAYS_THERE if limb is not None else away
        beside = self._beside(thing, own, there, 3 * long, mine=hand) if there_ is None else None if giver is None else own(giver)
        name = F.card.side(F.card.body["hand"], shape.side) if chain is None else chain.limb.bones[-1]
        best, wrist, last, comes = None, hand in F.wrists, None, None
        settles_in = hand in c.hands and takes is not None and hasattr(thing, "live") and t > 0 and there_ is None and min((u for u, says_ in plain.items() if u > t and any(k[0] == hand for k in says_)), default=math.inf) - t > SETTLES
        tells = on is not None and (wrist or chain is None and (clings or takes is not None and not lies))  # it is told how it is turned, whatever else the body then does, and is so wherever it goes with the thing
        soon = None if takes is not None or not clings or stays and not hasattr(thing, "live") else next((u for u, h, what in self._all_takes if h == hand and u > t and what is not None and holding.holding(what.of) is holding.holding(thing)), None)
        elsewhere = lambda says: any(c[0] == hand and (c[1] == ("off",) or isinstance(c[1], tuple) and c[1][0] == "on" and v and c[1][1] != on) for c, v in says.items())  # noqa: E731
        if soon is not None and any(elsewhere(plain[u]) for u in plain if t < u < soon):
            soon = None
        if soon is not None:  # it is on what it takes later, and has it so then
            until = min((u for u, h, what in self._all_takes if u > soon and (h == hand) != (what is not None and holding.holding(what.of) is holding.holding(thing))), default=math.inf)
        carries = takes is not None or soon is not None
        who, lasts = self._carried_by(hand, thing, t, plain) if clings and not carries else (None, t)
        later = self._used(hand, thing, shape, t, until if carries else lasts, plain, start, ahead, late, by_then, there if free == 1.0 else None, who) if (carries or clings) and on is not None and free else None
        to = next((to for u, to in sorted(((u, to) for (h, u), to in self._out_to.items() if h == hand and t < u <= until), key=lambda e: e[0])), None) if carries else None
        gives = to is not None or carries and any(o is holding.holding(thing) and t < u <= until + 1e-6 for o, u in self._taken_from(hand, self._all_takes, late, self._began, self._when))
        what = usual.what(gives=gives, takes=giver is not None or carries and (its := holding.held(thing)) is not None and its.hands and (who := its.in_hand()) and (its.hands[who - 1][0]() is not self._itself or its.hands[who - 1][1] != hand), uses=any(h == hand and t < u <= until for h, u in self._tips))
        leaves, tips = [], []  # places of it that the hand stays off: what of it is put somewhere, and where the one would have it who is given it
        if carries and hasattr(thing, "live"):
            whole = holding.holding(thing)
            tips = [self._tips_at(hand, u, whole, tip).mean(0) for (h, u), (tip, _) in self._tips.items() if h == hand and t < u <= until and tip is not None]
            leaves = tips + ([] if to is None or (p := self._left_to(to, whole)) is None else [p])
            tips, leaves = ([own(np.array(holding.moved(whole.now() if there_ is None else there_, tuple((whole.middle() + p).tolist())), float)) - there for p in v] for v in ({tuple(np.round(p, 6)): p for p in tips}.values(), leaves))
        for n in range(3 if chain is None else 8):  # where it then goes it may be turned a little otherwise, and so has it otherwise
            settles = n > 3 and not tells  # one that goes from hold to hold and back keeps where the thing is in it, and its fingers alone go on
            values, S, wants = ahead.then(late(hand, t), by_then)
            M = S.matrix(name)[0]
            turn = record._upright(M[None, :3, :3])[0][0] @ np.asarray(F.rig.bones[name]["rest"], float)[:3, :3].T @ shape.frame
            if was is not None:
                same = float(np.trace(was.T @ turn))
                if best is None or same > best[0] or tells:  # how a machine's hand is turned goes by where it is, far otherwise sometimes: as it is the least so
                    best = same, dict(says), angles, leans
                if same > 1 + 2 * math.cos(.03):
                    break
            was_free, was = free if was is None else 0.0, turn
            if on is not None and hand in wants:
                by = np.array([values.get((hand, ("by", g, i)), 0.0) for g in [next((w[1][1] for w in values if w[0] == hand and isinstance(w[1], tuple) and w[1][0] == "on" and values[w] > .5), None)] for i in range(3)], float).ravel()
                about = turned(*(values.get((hand, k), 0.0) for k in ("turn", "nod", "tilt")))[0]
                end = np.zeros(3) if chain is None else (np.asarray(chain.end, float) - shape.wrist) @ shape.frame  # its end is put there, and not what closes
                at, aside = (there - np.asarray(wants[hand], float)[0]) @ turn + end, about @ by @ turn
            else:
                on, at = None, (there - M[:3, 3]) @ turn
            elbow = F.elbow_at(S, shape.side)
            elbow = elbow if elbow is None else (elbow - M[:3, 3]) @ turn
            reach = None if on is None or chain is not None and not wrist else F.reach_at(S, shape.side) if chain is None else (S.matrix(chain.limb.bones[0])[0, :3, 3], .995 * chain.long)
            if reach is not None:  # from the wrist as it is wanted, which may be farther than it comes
                reach = (*((reach[0] - np.asarray(wants[hand], float)[0]) @ turn + end), reach[1])
            near = np.linalg.norm(at) < 6 * long or clings and float(np.linalg.norm(skin.nearest((own(tris) - there) @ turn, -at) + at, axis=1).min()) < 3 * long
            if not near and (takes is None or lies) or lies and on is None:
                return None  # it doesn't get there
            got = _gripped_so(self.plain, hand if chain is not None else shape.side, ways, (own(tris) - there) @ turn, at if near else None, "kept" if settles else near and on is None, elbow, (weight - there) @ turn, T.unit(down[None] @ turn)[0], heavy, away if chain is None or n < 2 else 8 * away,
                              None if beside is None else (beside - there) @ turn, 0.0 if was_free is None else was_free, reach, tuple(sorted((d, v) for d, v in of("drawing").items() if v)) if lies else (),
                              None if later is None else later.turned(turn), stays, self._mirrored(S, weight - there, down, turn) if (hand, t) in self._shared else None, what, np.array(leaves) @ turn if leaves else None, np.array(tips) @ turn if tips else None, settles_in and on is not None and later is not None and bool((later.which == t).any()))
            if got is None:
                if settles:
                    break
                return None
            at, angles, lean, comes = got
            comes = comes if settles_in and on is not None else None
            if later is not None and later.other.max() > 0:
                best_of = int(arms.each_cost(later.turned(turn), long, np.asarray(at, float)[None], _rolled(np.asarray(lean, float)[None]))[:, 0].argmin())
                self._round_rim |= {(h, u): best_of for h, u in self._at_mouth if h == hand and t < u <= until}
            at = np.asarray(at, float) + (0.0 if comes is None else comes[0])  # as it takes it
            lies = lies and not angles
            if tells and was_free:
                about = turned(*(values.get((hand, k), 0.0) for k in ("turn", "nod", "tilt")))[0]
                was = turn @ _rolled(np.asarray(lean, float)[None])[0]
                says |= {(hand, (w, i)): float(v) for w, row in zip(("fingers", "palm"), (about.T @ was)[:, [0, 2]].T * (1, -1, 1)) for i, v in enumerate(row)}
            elif any(lean):
                leans = {(hand, ("leans", i)): float(v) for i, v in enumerate(lean)}
                says |= leans
            if on is None:
                break
            says |= {(hand, ("held", on, i)): v for i, v in enumerate((*(shape.frame @ (at - end + aside @ _rolled(np.asarray(lean, float)[None])[0])).tolist(), 1.0))}
            says |= {k: 0.0 for k in says if k[0] == hand and isinstance(k[1], tuple) and k[1][:2] == ("half", on)}
            last = S, turn @ _rolled(np.asarray(lean, float)[None])[0], at - end + aside @ _rolled(np.asarray(lean, float)[None])[0]
        if on is not None and last is not None and free and not lies and not self._elbow_told(hand, t, plain, start):
            S, turn, at = last
            says |= self._elbow_goes(hand, shape, S, there - turn @ at, turn, t)
        if chain is not None and best is not None:
            _, said, angles, leans = best
            says |= said
        if lies:
            return None
        if clings and on is not None:
            ways_ = self._ways_now(on, by_then) if limb is None or who_ is not self._itself else mine[:3, [0, 2]].T.ravel()
            says |= {(hand, ("along", on)): 1.0} | {(hand, ("was", on, i)): float(v) for i, v in enumerate(ways_)}
        flat = {(hand, ("drawing", d)): float(d == "flat") for d in c.drawings.get(hand, ())} | {(hand, ("fitted",)): 1.0} | leans
        less = lambda f, k: HANDS["flat"][f][k] if hand in c.hands else 0.0  # noqa: E731  what its drawing has of it already
        wide = lambda f, k: grasp.row("open", f, shape)[k] if f in grasp.FINGERS else 0.0  # noqa: E731
        if comes is not None:
            bent = {(hand, ("joint", f, k)): float(a - less(f, k)) for f, row in comes[1].items() for k, a in enumerate(row)}
            self._from_above[hand, t] = bent, {(hand, ("joint", f, k)): float(a - less(f, k)) for f, row in angles.items() for k, a in enumerate(row)}, -(shape.frame @ comes[0]) * float(np.linalg.norm(A[:, 0]))
        closed, open_ = (flat | {(hand, ("joint", f, k)): float(a + m * (wide(f, k) - a) - less(f, k)) for f, row in angles.items() for k, a in enumerate(row)} for m in (0.0, grasp.COMES_OPEN))
        return closed, open_

    def _lies_on_somebody(self, hand: str, shape, on, part, says: dict, stands, told_where: bool) -> tuple | None:
        """The same of a hand that is laid on somebody else, on a shoulder, a back, a knee: on the skin there, its fingers on it too (`laid.on_somebody`), and it goes along as that turns."""
        F, side, (values, S, _), (A, b) = self.plain, hand.split(" ")[0], stands, self._stands_at()
        its, other = part.figure._itself, part.name.split(" ")[0]
        elbow, size, long = F.elbow_at(S, side), float(np.linalg.norm(A[:, 0])), float(np.linalg.norm(shape.knuckles - shape.wrist))
        if elbow is None or shape.wraps or (tris := its._skin_round(part, 4 * long * size, own=True)) is None:
            return None
        own = lambda p: np.linalg.solve(A, (np.asarray(p, float) - b).reshape(-1, 3).T).T  # noqa: E731
        there = np.asarray(self._goal_now(on, {}), float)
        shoulder = F.arm_at(S, side)[0]
        there = own(there)[0] + [float(says.get((hand, ("by", on, i)), 0.0)) for i in range(3)]
        up, comes = T.unit(np.linalg.solve(A, (0.0, 0.0, 1.0))[None])[0], T.unit((shoulder - there)[None])[0]
        prefers = .6 * up + .5 * comes
        if part.name.endswith(" shoulder"):  # on top of the near one, and round the far one from outside
            twin = own(its._part_now(f"{'left' if other == 'right' else 'right'} shoulder", part.still))[0]
            out = T.unit((there - twin)[None])[0]
            prefers = .9 * up + .4 * out if out @ comes > 0 else out + .25 * up
        inside = part.name not in its.plain.card.places and not told_where
        if (got := laid.on_somebody(shape, own(tris.reshape(-1, 3)).reshape(-1, 3, 3), there, inside, T.unit(prefers[None])[0], shoulder, elbow, sum(F._arm_long(side)))) is None:
            return None
        turn, at, angles = got
        says |= {(hand, (w, i)): float(v) for w, row in (("fingers", turn[:, 0]), ("palm", turn[:, 2])) for i, v in enumerate(row * (1, -1, 1))}
        says |= {(hand, ("held", on, i)): float(v) for i, v in enumerate((*(shape.frame @ at), 1.0))} | {(hand, ("along", on)): 1.0} | {(hand, ("was", on, i)): float(v) for i, v in enumerate(self._ways_now(on, {}))}
        says |= {k: 0.0 for k in says if k[0] == hand and isinstance(k[1], tuple) and k[1][:2] == ("half", on)}
        flat = {(hand, ("drawing", d)): float(d == "flat") for d in self._controls.drawings.get(hand, ())} | {(hand, ("fitted",)): 1.0} | {(hand, ("leans", i)): 0.0 for i in range(3)}
        closed, open_ = (flat | {(hand, ("joint", f, k)): float(a + m * (wide - a) - HANDS["flat"][f][k]) for f, row in (angles or {}).items() for k, (a, wide) in enumerate(zip(row, grasp.row("open", f, shape)))} for m in (0.0, grasp.COMES_OPEN))
        return closed, open_

    def _goes_round_it(self, hand: str, limb: tuple, says: dict, S) -> dict:
        """How a hand is turned that goes round a limb, `_limb_there`: its fingers across that and on from where its own arm comes, its palm down or in to its body; not where the pose says so itself."""
        F, A = self.plain, self._stands_at()[0]
        if any((hand, (w, 0)) in says for w in ("fingers", "palm")):
            return {}
        side = hand.split(" ")[0]
        at, along = np.linalg.solve(A, limb[2] - self._stands_at()[1]), T.unit(np.linalg.solve(A, limb[1])[None])[0]
        inward = np.array([-1.0 if side == "left" else 1.0, 0.0, 0.0])
        comes = T.unit((at - F.arm_at(S, side)[0])[None])[0] + INWARD * inward
        fingers = T.unit((comes - (comes @ along) * along)[None])[0]
        palm = np.cross(along, fingers)
        palm = palm * (1.0 if palm @ (.6 * inward + (0.0, 0.0, -.8)) >= 0 else -1.0)
        return {(hand, (w, i)): float(v) for w, row in (("fingers", fingers), ("palm", palm)) for i, v in enumerate(row * (1, -1, 1))}

    def _settles(self, hand: str, taken: float, start):
        its = self._from_above.get((hand, taken)) if taken >= 0 else self._itself._goes_up.get(_by_joints(hand, start))
        return None if its is None else its[2]

    def _mirrored(self, S, middle, down, turn) -> tuple | None:
        """By what its two hands mirror each other that have one thing, in the one's own frame: the thing's middle, and level from shoulder to shoulder."""
        arms = [self.plain.arm_at(S, side) for side in ("right", "left")]
        if None in arms:
            return None
        way = arms[0][0] - arms[1][0]
        return middle @ turn, T.unit((way - way @ down * down)[None])[0] @ turn

    def _used(self, hand, thing, shape, t, until, plain, start, ahead, late, by_then, takes=None, who=None) -> arms.Places | None:
        """Where a hand has what it takes at a pose, if that is a place (`takes`), and where it brings it, up to where it puts that down (`grasp.Task.later`): from the thing's middle there, all turned back by what
        the thing is turned on the way. `who`: which other hand brings it there, if this one only has hold of it."""
        F, out, up = self.plain, [], T.unit(np.linalg.solve(self._stands_at()[0], (0.0, 0.0, 1.0))[None])[0]
        last, of, inv = None, None, np.linalg.inv(self._stands_at()[0])
        some = [(np.zeros(3), np.eye(3), None)]  # for each place on it that would do as well: that, how it is aimed, and its ways round
        points = self._points_of(thing)
        if takes is not None and (arm := self._arm_there(hand, shape, ahead.then(late(hand, t), by_then)[1], takes)) is not None:
            shoulder, way, long, balls, lines, behind = arm
            out.append((shoulder, way, up, long, 0.0, t, balls, lines, takes, np.eye(3), np.zeros(3), behind, -1, TAKES))
        who = who or hand
        moments = sorted(u for u in plain if t < u <= until) if who in self._controls.hands or who in F.wrists else ()
        ahead.soon([late(who, u) for u in moments], by_then)
        for u in moments:
            says = plain[u]
            told, way, by, winds = self._way_there(who, u)
            if (who, u) in self._rid or any((who, ("with", w)) in says for w in ("palm", "fingers", "pinch", "wrist")):
                some = [(np.zeros(3), *((np.eye(3), None) if (who, u) in self._rid else its[1:])) for its in some]
            if told is None and way is None and last is not None and _is_mouth(last) and any(c[0] == who and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5 and not _is_mouth(c[1][1]) for c, v in says.items()):
                some = [(np.zeros(3), np.eye(3), None)] * len(some)  # from the mouth it goes back to how it was carried
            if told is not None or by is not None:
                of = of or holding.holding(thing)
                own = self._tips_at(who, u, of, told if told is not None else by)
                some, own = some * len(own) if len(some) == 1 else some, own if len(own) > 1 else own.repeat(len(some), 0)
            as_held = lambda v: inv @ np.array(holding.turned((by_then.get((of, hand)) or of.now())[1], tuple(v)), float)  # noqa: B023, E731
            for k, (tip, aimed, round_) in enumerate(some):
                if told is not None:
                    tip = as_held(own[k])
                if way is not None and (by is not None or np.linalg.norm(tip) > 1e-9) and np.linalg.norm(line := as_held(own[k]) - as_held(self._looks_from(of, own[k]))) > 1e-6:
                    aimed = _least_turn(aimed @ line, way) @ aimed
                    round_ = self._ways_round(of, own[k], way, False)
                    round_ = (*round_[:2], 0.0) if winds else round_
                some[k] = tip, aimed, round_
            goal = next((c[1][1] for c, v in says.items() if c[0] == who and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), last if told is not None or way is not None else None)
            last = goal or last
            if goal is None or goal.passes or any((who, (w, 0)) in says for w in ("fingers", "palm")):
                continue
            values, S, _ = ahead.then(late(who, u), by_then)
            if (g := next((w[1][1] for w in values if w[0] == who and isinstance(w[1], tuple) and w[1][0] == "on" and values[w] > .5), None)) is None:
                continue
            p = np.asarray(F.where(g, S, values), float)[0] + [values.get((who, ("by", g, i)), 0.0) for i in range(3)]
            if (arm := self._arm_there(hand, shape, S, p)) is None:
                continue
            shoulder, way, long, balls, lines, behind = arm
            about, was = (turned(*(float(v.get((who, k), 0.0)) for k in ("turn", "nod", "tilt")))[0] for v in (values, {**start, **plain[t]}))
            stood = T.unit(as_held((0.0, 0.0, 1.0))[None])[0] if some[0][2] is not None else up
            left, there = None, np.zeros(3)
            if (to := self._out_to.get((who, u))) is not None:
                left, there = self._to_whom(to, holding.holding(thing), p, lambda v: inv @ np.array(holding.turned((by_then.get((holding.holding(thing), hand)) or holding.holding(thing).now())[1], tuple(v)), float))  # noqa: B023
            still, rows = self._round_up() if not any((who, ("with", w)) in says for w in ("wrist",)) and (who, t) not in self._shared else (np.eye(3)[None], (0.0,), 0.0), []
            for k, (tip, aimed, round_) in enumerate(some):
                for R, dear in zip(*(turns := round_ or still)[:2]):
                    back = about @ R @ was.T @ aimed  # a row times this is turned back
                    q = p - back @ tip
                    dear = dear + arms.thing_in_way(points @ back.T + q, balls[np.linalg.norm(balls[:, :3] - p, axis=1) > 1.3 * balls[:, 3]], lines, grasp._long(shape))
                    if left is not None:
                        dear = dear + _on_whose_side(back @ left, there)
                    rows.append((shoulder, way, up, long, dear + turns[2] * (1 - float(back @ stood @ up)), u, balls, lines, q, back, there, behind, k if len(some) > 1 else -1, TAKES if (who, u) in self._rid else 1.0))
            least = min(row[4] for row in rows)
            out += rows if len(some) == 1 else [row for row in rows if row[4] < least + 1.0 or row[4] <= min(it[4] for it in rows if it[-2] == row[-2])]  # what is dear by itself isn't what an arm would have
        return arms.Places.of([_turned_back(*row) for row in out], 0.0 if hand in F.wrists else 1.0 if shape.side == "left" else -1.0)

    def _points_of(self, thing) -> np.ndarray:
        """Some points of a thing's skin that lie apart, from its middle, as this line of the script has it, by the figure's own size and ways."""
        def there():
            if not hasattr(thing, "live") or (tris := skin.of(thing)) is None:
                return np.zeros((0, 3))
            P = tris.reshape(-1, 3)
            P = P[np.linspace(0, len(P) - 1, min(len(P), 4000)).astype(int)]
            kept = [int(np.linalg.norm(P - P.mean(0), axis=1).argmax())]
            far = np.linalg.norm(P - P[kept[0]], axis=1)
            while len(kept) < 24 and far.max() > 1e-6:
                kept.append(int(far.argmax()))
                far = np.minimum(far, np.linalg.norm(P - P[kept[-1]], axis=1))
            return (P[kept] - goal_now(Goal(thing))) @ np.linalg.inv(self._stands_at()[0]).T

        return once((id(thing), "points", id(self._itself)), there)

    def _beside(self, thing, own, there, reach: float, has: bool = False, mine: str = ""):
        """The skin of what stands near a thing that nobody has in a hand, in the figure's own space: the table that it is on, a wall behind it. None of that, None. By a thing that somebody has, that one's hand, unless this one `has` it or it is `mine`."""
        if not has and (its := holding.held(thing)) is not None and its.hands and (who := its.who_now()):
            f, hand = its.hands[who - 1][0](), its.hands[who - 1][1]
            if isinstance(f, Figure) and not f._puts(hand):  # what has it on
                return None if (tris := f._skin_round(f._part(hand), reach * float(np.linalg.norm(self._stands_at()[0][:, 0])))) is None else own(tris)
            if not isinstance(f, Figure) or f is self._itself and hand == mine:
                return None
            stands = _Stands((None, f._state_now(), None))
            stands.at = f._stands_at()
            return None if (tris := f._hand_there(hand, stands)) is None else own(tris)
        out = []
        for _, tris in self._others(thing):
            tris = own(tris)
            low, high = tris.min(1), tris.max(1)
            near = (np.linalg.norm(np.clip(there, low, high) - there, axis=1) < reach)
            if near.any():
                out.append(tris[near] if near.sum() < .5 * len(near) and len(near) > 5000 else tris)
        return np.concatenate(out) if out else None

    def _others(self, thing):
        """What stands in the scene besides a thing, the figures and what is in hands: `(a member, its triangles)`."""
        state = _script()
        family = {id(m) for h in (() if thing is None else (thing, thing if state is None else state.state(thing))) for m in h.get_family()}
        for h in on_stage(self._itself.node):
            for m in () if isinstance(h, Figure) else h.get_family():
                if id(m) in family or isinstance(m, Figure) or m.node is None or (of := holding.held(m)) is not None and of.hands and of.who_now():
                    continue
                if (tris := once((id(m), "skin"), lambda m=m: skin.of_one(m))) is not None:
                    yield m, tris

    # What its hands take, carry and put down (`rig.holding`).
    def _puts(self, hand: str) -> bool:
        return hand in self._controls.limbs

    def _late(self, overlap=None):
        """`late(hand, t)` for `_through_hands`."""
        late = {**OVERLAP, **(overlap if isinstance(overlap, dict) else {} if overlap is None else dict.fromkeys(OVERLAP, overlap))}
        return lambda hand, t: t + (late.get(hand, late.get("hands", 0.0)) if self._puts(hand) else late.get("hands", 0.0)) if t else 0.0  # what is put on is there as the hand that brings it

    def _comes_late(self, how):
        return self._late(how.get("overlap"))

    def _at_hand(self, hand: str) -> None:
        for still in (False, "looks", True):
            self._part(hand, still)

    def _on_it(self, says, hand: str, of) -> set:
        return {c[1][1] for c in says if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and isinstance(c[1][1].at, Follows) and holding.held(c[1][1].at.of) is of}

    def _foresees(self, plain, start, through) -> "_Ahead":
        return _Ahead(self, plain, start, through)

    def _brings(self, plain, hand: str, of, grip, start, after: float, until: float, lies=None, use=None, stands=None, slid=None) -> list:
        F, turns, out = self.plain, {k: start.get((hand, k), 0.0) for k in ("turn", "nod", "tilt")}, []
        size = float(np.linalg.norm(self._stands_at()[0][:, 0]))
        shape = F.hand(hand) if hand in F.wrists else F.hand(hand.split(" ")[0]) if hand in self._controls.hands else None
        its = np.array(use[1:], float) if use is not None and use[0] > .5 else None  # what is put at places of what it has, as the hand has that, and how the hand is turned
        on_ = [c[1][1] for c, v in start.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5]
        ways = tuple((hand, (w, i)) for w in ("fingers", "palm") for i in range(3))
        aimed = its is not None and use[0] > .9  # and not only carried another way round
        since = of.middle() - self._middle  # the hand goes by where its middle was as it took it, and the script may have moved it in the hand
        came, gone, goes_, lay = grip, np.zeros(3), None, None
        if slid is not None:
            gone, goes_, lay = (np.asarray(v, float) for v in slid)
            self._sits.setdefault(hand, []).append((self._late_now(hand, after) if after > 0 else 0.0, of, gone))
            grip = [*(np.asarray(came[:3], float) + gone / size).tolist(), *came[3:]]
        for t, says in sorted(plain.items(), key=lambda e: e[0]):
            before, on_ = on_, [c[1][1] for c in says if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and says[c]] or on_
            tip, way, looks_by, winds = self._way_there(hand, t)
            if way is not None:
                says |= {(hand, k): 0.0 for k in turns if (hand, k) not in says}
            turns = {k: says.get((hand, k), v) for k, v in turns.items()}
            whole = any((hand, ("with", w)) in says for w in ("palm", "fingers", "pinch", "wrist"))
            goals = [g for g in on_ if says.get((hand, ("on", g)))] or (on_ if tip is not None or way is not None or whole and its is not None else [])
            if not after < t <= until or not goals:
                continue
            self._put.add((hand, t))
            was, went = its, None
            if goes_ is not None:  # in its palm, or as it came on it: where it puts it down, or has it no higher than it lay
                there = None if (hand, t) in self._rid or tip is not None or way is not None else self._there(hand, shape, np.array(grip[3:9], float), stands(t))
                A, b = self._stands_at()
                to = np.zeros(3) if (hand, t) in self._rid or there is not None and float((A @ there[1] + b)[2] - lay[2]) < .5 * size * grasp._long(shape) else goes_
                its = None if its is None else np.r_[its[:3] + (to - gone) / size, its[3:]]
                went = None if np.allclose(to, gone) else to.tolist()
                gone, grip = to, [*(np.asarray(came[:3], float) + to / size).tolist(), *came[3:]]
                self._sits[hand].append((self._late_now(hand, t), of, gone))
            if looks_by is None and way is None and its is not None and any(map(_is_mouth, before)) and not any(map(_is_mouth, goals)):  # from the mouth it goes back to how it was carried
                its, aimed = None, False
            by = np.array(grip[:3], float) if its is None else its[:3]
            if whole or (hand, t) in self._rid:
                by = np.array(grip[:3], float)  # its middle again
            turn = np.array(grip[3:9], float) if its is None or (hand, t) in self._rid else its[3:]
            has, there = lambda own: np.array(grip[:3], float) + np.array(holding.turned(lies[3:], tuple(own + since)), float) / size, None if stands is None or way is None else stands(t)  # noqa: E731
            some = np.array(holding.turned((lies[3], *(-v for v in lies[4:])), tuple(size * (by - grip[:3]))), float)[None] - since if looks_by is None else self._tips_at(hand, t, of, looks_by)
            if len(some) > 1 and (hand, t) not in self._round_rim and there is not None:  # it had the thing before, or was told how: that of them which is best as it has it
                costs = [self._way_to_look(hand, shape, turn, has(own), own, way, there, (of, has(np.zeros(3)), lies, size), was is not None, winds, True)[1] + .1 * (k > 0) for k, own in enumerate(some)]
                self._round_rim |= {(h, u): int(np.argmin(costs)) for h, u in self._at_mouth if h == hand and t <= u <= until}
            own = some[self._round_rim.get((hand, t), 0) % len(some)]
            by = by if tip is None else has(own)
            if way is not None:
                turn, _ = self._way_to_look(hand, shape, turn, by, own, way, there, (of, has(np.zeros(3)), lies, size), was is not None, winds, looks_by is not None)
            if (on_whom := self._puts_on.get((hand, t))) is not None and stands is not None and shape is not None:  # as it goes there, however the hand has it
                part, own_way, S = *on_whom, stands(t)[1]
                bone, M = self._goes_with(part)
                R = T.from_quat(np.array([own_way, (lies[3], *(-v for v in lies[4:]))], float))
                about = turned(*(turns[k] for k in ("turn", "nod", "tilt")))[0]
                by, turn, tip = np.array(grip[:3], float), (about.T @ record._upright((S.matrix(bone) @ M)[:, :3, :3])[0][0] @ R[0] @ R[1] @ shape.frame)[:, [0, 2]].T.ravel() * np.tile((1, -1, 1), 2), 0
            turn = np.array([says.get(c, v) for c, v in zip(ways, turn)], float)
            rid = (hand, t) in self._rid
            aimed = not rid and (aimed or way is not None or tip is not None)
            goes = not (rid or aimed or stands is None or shape is None or grip[11] > .5 or says.get((hand, ("with", "wrist"))) or of in self._shared.values() or goals[0].passes or any(c in says for c in ways))
            if goes and not np.allclose(best := self._easiest(hand, shape, turn, by, stands(t), np.zeros(3), self._round_up(), to=None if (to := self._out_to.get((hand, t))) is None else (to, of, lies), points=self._in_hand(of, grip, lies))[0], turn):
                turn, tip = best, 0
            if stands is not None and shape is not None and np.any(turn) and not goals[0].passes and not grip[11] > .5 and not self._elbow_told(hand, t, plain, start):
                says |= self._elbow_for(hand, shape, turn, by, stands(t), t)
            its = np.r_[by, turn] if tip is not None or way is not None or its is not None and not rid else None
            if its is not None or was is not None:
                out.append((t, [0.0] * 10 if its is None else [1.0 if aimed else .75, *its.tolist()], went))
            elif went is not None:
                out.append((t, None, went))
            for g in goals:
                says |= {(hand, ("held", g, i)): float(v) for i, v in enumerate((*by, 1.0))}
                says |= {c: 0.0 for c in says if c[0] == hand and isinstance(c[1], tuple) and c[1][:2] == ("half", g)}  # not the hand, the thing goes there
            if hand in F.chains:
                if (its is not None or was is not None) and hand in F.wrists:
                    says |= {c: float(v) for c, v in zip(ways, turn)}
                continue
            says |= {(hand, k): v for k, v in turns.items() if v} | {(hand, ("leans", i)): 0.0 for i in range(3)}  # it goes on being turned so, by what `_gripped` found and nothing besides
            if its is not None or not any((hand, (w, 0)) in says for w in ("fingers", "palm")):
                says |= {c: float(v) for c, v in zip(ways, turn)}
            if (hand, ("with", "wrist")) not in says:
                says |= {(hand, ("with", w)): grip[9 + k] for k, w in enumerate(("fingers", "pinch", "wrist"))}
        return out

    def _way_to_look(self, hand, shape, turn, by, own, way, stands, held, again: bool, winds: bool, told: bool) -> tuple:
        """How a hand is turned that has a place on what it holds (`own`, and `by` as the hand has that) look a `way`, and what that costs its arm. `held`: the thing, how the hand has it, and the figure's size."""
        of, grip, lies, size = held
        as_held = lambda v: np.array(holding.turned(lies[3:], tuple(v)), float)  # noqa: E731
        weight = self._looks_from(of, own) if told or np.any(abs(own) > 1e-9) else self._weight_of(of)
        turn = self._aimed(hand, shape, turn, as_held(own) / size, as_held(weight) / size, way, told)
        if stands is None:
            return turn, 0.0
        by_turns, dear, stood = self._ways_round(of, own, way, again)
        return self._easiest(hand, shape, turn, by, stands, T.unit(as_held((0.0, 0.0, 1.0))[None])[0], (by_turns, dear, 0.0 if winds else stood), points=self._in_hand(of, grip, lies))

    def _in_hand(self, of, grip, lies) -> np.ndarray:
        """Points of a thing's skin (`_points_of`) from the wrist, as a hand has it: `grip` its middle, `lies` how it is turned there."""
        A = self._stands_at()[0]
        own = self._points_of(of.thing()) @ (A.T / float(np.linalg.norm(A[:, 0])))
        back = holding.back(of.now())
        return np.array(grip[:3], float) + np.array([holding.turned(lies[3:], holding.turned(back[1], tuple(v.tolist()))) for v in own], float).reshape(-1, 3)

    def _aimed(self, hand, shape, turn, by, weight, way, told: bool) -> np.ndarray:
        """How a hand is turned, its fingers and its palm, that has what it holds look a way, turned as little as that takes from how it was: `by` looks that way from `weight`, both from the
        thing's middle and as the hand has them. `told`: which place, which may be the middle."""
        if shape is None or not np.any(turn):
            raise ValueError(f"{hand}: what it has can't be aimed, for this hand doesn't turn by itself")
        if not np.linalg.norm(by - weight) > 1e-6 or not told and not np.linalg.norm(by) > 1e-6:
            raise ValueError(f"{hand}: `aims` is the way that a place on what it has looks, so say which: `\"with\"` a point of the scene on it as it is now, or a part of it")
        f, p = turn.reshape(2, 3) * (1, -1, 1)
        R = np.stack([f, np.cross(p, f), p], 1) @ shape.frame.T
        return (_least_turn(R @ (by - weight), way) @ np.stack([f, p], 1)).T.ravel() * np.tile((1, -1, 1), 2)

    def _to_whom(self, to, of, p, as_held) -> tuple:
        """Of a thing that is held out at a place to somebody: where from its weight that one would have a hand on it, by a third of its size and as `as_held` turns it, and the way to that one, level."""
        A, b = self._stands_at()
        up = T.unit(np.linalg.solve(A, (0.0, 0.0, 1.0))[None])[0]
        there = np.linalg.solve(A, (to._stands_at()[1] if isinstance(to, Figure) else np.asarray(Follows(to).now(), float)) - b) - p
        there = T.unit((there - there @ up * up)[None])[0]
        if (theirs := self._left_to(to, of)) is None:
            return None, there
        return np.asarray(as_held((theirs - self._weight_of(of)).tolist()), float) / max(.35 * float(np.ptp(skin.of(of.thing()).reshape(-1, 3), 0).max()), 1e-9), there

    def _there(self, hand, shape, turn, stands) -> tuple | None:
        """Where a hand has what it holds in a pose, `(the rig, the place, the ways of the hand there by what else turns it)`; None where that is no place."""
        values, S, _ = stands
        goal = next((w[1][1] for w in values if w[0] == hand and isinstance(w[1], tuple) and w[1][0] == "on" and values[w] > .5), None)
        if goal is None:
            return None
        f, q = turn.reshape(2, 3) * (1, -1, 1)
        about = turned(*(float(values.get((hand, k), 0.0)) for k in ("turn", "nod", "tilt")))[0]
        return S, np.asarray(self.plain.where(goal, S, values), float)[0] + [values.get((hand, ("by", goal, i)), 0.0) for i in range(3)], np.stack([f, np.cross(q, f), q], 1), about

    def _elbow_for(self, hand, shape, turn, by, stands, t) -> dict:
        """What a pose says of the elbow of a hand that has what it holds so (`_elbow_goes`)."""
        if (there := self._there(hand, shape, turn, stands)) is None:
            return {}
        S, p, its, about = there
        return self._elbow_goes(hand, shape, S, p - about @ its @ (by @ shape.frame), about @ its, t)

    def _easiest(self, hand, shape, turn, by, stands, stood, round_, to=None, points=None) -> tuple:
        """Of the ways round that a hand may have what it aims, the one that is best for its arm, and what that costs: it has the thing stand as it `stood`, both from the hand as it has it, as `arms.cost` counts when the thing is
        taken. `to`: to whom it is held out, `(who, the thing's `holding`, how the hand has it)`: what is left to that one is on that one's side."""
        if (there := self._there(hand, shape, turn, stands)) is None or (arm := self._arm_there(hand, shape, there[0], there[1])) is None:
            return turn, 0.0
        (_, p, its, about), (shoulder, way, long, balls, lines, behind), up = there, arm, T.unit(np.linalg.solve(self._stands_at()[0], (0.0, 0.0, 1.0))[None])[0]
        rows, left, goes = [], None, np.zeros(3)
        if to is not None:
            left, goes = self._to_whom(to[0], to[1], p, lambda v: np.array(holding.turned(to[2][3:], tuple(v)), float) @ shape.frame)
        balls_ = balls[np.linalg.norm(balls[:, :3] - p, axis=1) > 1.3 * balls[:, 3]]
        for k, (R, dear) in enumerate(zip(*round_[:2])):
            to_ = about @ R @ its  # from the hand's frame
            if left is not None:
                dear = dear + _on_whose_side(to_ @ left, goes)
            if points is not None:  # the thing's, from the wrist and as the hand has them
                dear = dear + arms.thing_in_way(p + (points - by) @ shape.frame @ to_.T, balls_, lines, grasp._long(shape))
            rows.append(_turned_back(shoulder, way, up, long, dear + round_[2] * (1 - float(to_ @ (stood @ shape.frame) @ up)), k, balls, lines, p, to_, goes, behind))
        cost, _ = arms.ease(arms.Places.of(rows, 0.0 if hand in self.plain.wrists else 1.0 if shape.side == "left" else -1.0), grasp._long(shape), (by @ shape.frame)[None], np.eye(3)[None])
        return (round_[0][int(cost[0].argmin())] @ its)[:, [0, 2]].T.ravel() * np.tile((1, -1, 1), 2), float(cost[0].min())

    def _gripped(self, stands, hand: str, what, of, hand_at: tuple, there: tuple) -> list:
        F, (values, S, wanted), (A, b) = self.plain, stands, stands.at
        if np.ptp(sizes := np.linalg.norm(A, axis=0)) > 1e-3 * sizes.max():
            raise NotImplementedError(f"{self._itself!r} is stretched along one way, and a hand of such a figure can't hold a thing yet: scale it evenly")
        bone, M = self._goes_with(hand)
        M = (S.matrix(bone) @ M)[0]
        wants = np.asarray(wanted.get(hand, M[None, :3, 3]), float)[0]  # what flies there will be where the hand then is, however far it is now
        middle = np.linalg.solve(A, np.array(holding.moved(there, of.middle())) - b)
        shape = F.hand(hand.split(" ")[0]) if hand in F._controls.hands else F.hand(hand) if hand in F.wrists else None
        about = turned(*(values.get((hand, k), 0.0) for k in ("turn", "nod", "tilt")))[0]
        R = record._upright(M[None, :3, :3])[0][0]
        way = (about.T @ R @ shape.frame)[:, [0, 2]].T * (1, -1, 1) if shape is not None else np.zeros((2, 3))
        by = R.T @ (middle - wants)  # as the hand has it, with which it turns
        return [*by, *way.ravel(), *(values.get((hand, ("with", w)), 0.0) for w in ("fingers", "pinch", "wrist"))]

    def _limb_at(self, hand: str, still) -> tuple:
        """Where a hand is in the scene and how it is turned, at every moment (`holding.Held`)."""
        it = self._itself
        it._part(hand, still)
        r, node = it._reads(list(it._parts).index(hand + _STILL[still])), it.node
        x, y, z, w = (node.read("rotation", i) for i in range(4))
        size, half = node.read("scale", 0), node.read("angle") / 2
        stands = holding.on((tuple(node.read("translation", i) for i in range(3)), (w, x, y, z)), ((0.0, 0.0, 0.0), (X.cos(half), 0.0, 0.0, X.sin(half))))
        return holding.on(stands, (tuple(size * v for v in r[:3]), tuple(r[3:7])))

    def _numbered(self, values: dict, more=(), lies: dict | None = None) -> tuple:
        """Values with the goals that lie in the scene, those of `more` too, at the places where they are at this line of the script, for the plain
        form; and what stands for each. `lies`: where things that its hands hold lie by themselves by then."""
        goals = [g for g in dict.fromkeys([*more, *_goals(values)]) if g is not None and not isinstance(g.at, str)]
        own = {g: self._by_own(g, True) for g in goals}
        for g, its in own.items():
            g.own = tuple(dict.fromkeys(part for part, _ in its if part not in self._controls.hands))
        over = {g: _numbered_as(g) for g in goals}
        values = {_with(w, over): v for w, v in values.items()}
        values |= {("place", (over[g], *k)): v for g, its in own.items() for k, v in its.items()}
        if goals:
            A, b = self._stands_at()
            values |= {("place", (over[g], i)): x for g in goals for i, x in enumerate((0.0, 0.0, 0.0) if g.own or own[g] and isinstance(g.at.of, Part) else np.linalg.solve(A, np.asarray(self._goal_now(g, lies or {}), float) - b))}
            for g in goals:
                if any(isinstance(w, tuple) and w[0] == "along" and w[1] is over[g] for _, w in values):
                    values |= {("place", (over[g], 3 + i)): x for i, x in enumerate((1.0, 0.0, 0.0, 0.0, 0.0, 1.0) if own[g] and isinstance(g.at.of, Part) else self._ways_now(g, lies or {}))}
                    if (its := self._in_other_now(g)) is not None:
                        values |= {("place", (over[g], its[0], i)): x for i, x in zip(("has", *range(9)), (1.0, *its[1]))}
            of = {w[:2]: n for n, w in values if isinstance(w, tuple) and w[0] == "half"}
            for w, n in of.items():
                values |= {(n, (*w, i)): x for i, x in enumerate(_along(A.T, [values.get((n, (*w, i)), 0.0) for i in range(3)]))}
        return values, over

    def _place_here(self, goal: Goal, second: float | None = None):
        """Where a goal is at this line of the script, in the figure's own space, that by a second of the act."""
        if isinstance(goal.at, str):
            return self.plain._place_now(goal)
        goal = self._brought(goal, second) or goal
        with self._as_at(second):
            A, b = self._stands_at()
        lies = {(of, hand): there for (hand, _), (of, there) in reversed(self._taken_at.items())} if goal.on else {}  # as it first takes it, wherever that then is
        with self._others_as_at(second):
            return np.linalg.solve(A, np.asarray(self._goal_now(goal, lies), float) - b)

    def _brought(self, goal: Goal, second: float | None) -> Goal | None:
        """Where another hand of its own has brought the thing that a goal is by a second of the act, as the poses say it; None if none has."""
        if second is None or not goal.on or not self._poses or not isinstance(goal.at, Follows) or not hasattr(goal.at.of, "get_center"):
            return None
        who, _ = self._carried_by(goal.on, goal.at.of, second, {})
        to = who and next((c[1][1] for t in sorted((t for t in self._poses if t <= second), reverse=True) for c, v in self._poses[t].items() if c[0] == who and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5 and c[1][1] != goal and not c[1][1].passes), None)
        return to if to is not None and not isinstance(to.at, str) else None

    def _there_here(self, p, second: float | None = None):
        """Where a point of the figure's own space is in the scene, at this line of the script or by a second of the act."""
        with self._as_at(second):
            A, b = self._stands_at()
        return A @ np.asarray(p, float) + b

    def _goal_now(self, goal: Goal, lies: dict):
        """Where a goal in the scene is at this line of the script, for the hand that is on it or for a look."""
        of = holding.held(goal.at.of) if isinstance(goal.at, Follows) and hasattr(goal.at.of, "get_center") else None
        if of is None or not of.hands:
            if isinstance(goal.at, Follows) and isinstance(p := goal.at.of, Part) and (still := self._looks_back(goal.at)):
                return goal.at.beside(p.figure._itself._part_now(p.name, still))  # as `_place` has it
            return goal_now(goal)
        middle = of.middle(goal.at.of)
        if not goal.on:
            return goal.at.beside(holding.moved(of.now("looks"), middle))
        how = lies.get((of, goal.on)) or (lies.get(of) if any(f() is self._itself and h == goal.on for f, h in of.hands) else None)
        if how is None:
            how = of.aside_now(self._itself, goal.on)
        return holding.moved(how, middle)

    def _goes_meanwhile(self, goal: Goal, seconds, lies: dict) -> np.ndarray | None:
        """Where a goal on another figure is at some seconds of the act, a row each, as that one acts or walks in the same play; None of one that nothing moves meanwhile."""
        part = goal.at.of if isinstance(goal.at, Follows) and isinstance(goal.at.of, Part) else None
        if part is None or goal.own or self._when is None or self._when.play is None or not (its := part.figure._itself)._acts_beside(self._when):
            return None
        some = np.linspace(seconds[0], seconds[-1], max(int((seconds[-1] - seconds[0]) * .5 * LOOKS_AT_OTHERS), 1) + 1)
        rows = []
        for s in some:
            with self._others_as_at(s):
                rows.append(self._goal_now(goal, lies))
        return np.stack([np.interp(seconds, some, v) for v in np.array(rows, float).T], 1)

    def _turns_meanwhile(self, goal: Goal, seconds, lies: dict) -> np.ndarray:
        """Which way what a hand has hold of goes at some seconds of the act, as `_ways_now` has it, a row each: that may turn, and so may the figure as it walks."""
        some = np.linspace(seconds[0], seconds[-1], max(int((seconds[-1] - seconds[0]) * .5 * LOOKS_AT_OTHERS), 1) + 1)
        rows = []
        for s in some:
            with self._as_at(s):
                rows.append(self._ways_now(goal, lies))
        return np.stack([np.interp(seconds, some, v) for v in np.array(rows, float).T], 1)

    def _acts_beside(self, when) -> bool:
        """Whether it acts or walks in the play of another figure's act, beside that."""
        return bool(when.others_of(self)) or any(w._during[0] == when.play for w in self._itself._walks)

    def _ways_now(self, goal: Goal, lies: dict) -> list:
        """Which way two of the own ways of what a hand has hold of go at this line of the script, in the figure's own space: six numbers."""
        it, of = self._turns_with(goal)
        if isinstance(goal.at, Meets):
            M = np.zeros((3, 3))
            M[:, 0], M[:, 2] = goal.at.turned()
        elif isinstance(it, Part):
            f = it.figure._itself
            M = f._stands_at()[0] @ f._bone_now(it.name, it.still)[0, :3, :3]
        else:
            M = _lies_so(it)[0]
        x, z = tuple(M[:, 0]), tuple(M[:, 2])
        if of is not None:
            how = lies.get((of, goal.on)) or lies.get(of) or of.aside_now(self._itself, goal.on)
            x, z = (holding.turned(how[1], v) for v in (x, z))
        A = self._stands_at()[0]
        return [float(v) for w in (x, z) for v in np.linalg.solve(A, np.asarray(w, float))]

    def _in_other_now(self, goal: Goal) -> tuple | None:
        """The other hand of this figure that has at this line of the script what this goal's limb has hold of, and how that lies in it, as `Figure._in_other` asks."""
        it, of = self._turns_with(goal)
        if of is None or not (n := of.in_hand()) or of.hands[n - 1][0]() is not self._itself or of.hands[n - 1][1] not in self._controls.hands or of.hands[n - 1][1] == goal.on:
            return None
        v = now([of._value(n, holding.IN, i) for i in range(7)], "how a thing lies in a hand")
        lies, M, size = holding.pose(tuple(v)), _lies_so(it)[0], float(np.linalg.norm(self._stands_at()[0][:, 0]))
        return of.hands[n - 1][1], [*(float(x) / size for x in holding.moved(lies, of.middle(goal.at.of))), *(float(x) for k in (0, 2) for x in holding.turned(lies[1], tuple(M[:, k])))]

    def _in_others(self, goal: Goal) -> dict:
        """The same at every moment, for each other hand of this figure that ever has it: `{(the hand, i): an expression}`."""
        one, of = self._turns_with(goal)
        out, size = {}, X.sqrt(sum(self._itself.node.read_world(i) ** 2 for i in range(3)))
        for n, (f, hand) in enumerate([] if of is None else of.hands, 1):
            if f() is self._itself and hand in self._controls.hands and hand != goal.on:
                lies = of._pose(holding.IN)
                row = [*(x / size for x in of.seen(lies, goal.at.of)), *(x for k in ((0, 1, 2), (8, 9, 10)) for x in holding.turned(lies[1], tuple(one.node.read_world(i, frame=of.node) for i in k)))]
                out |= {(hand, i): x for i, x in enumerate(row)} | {(hand, "has"): X.where(X.eq(of.kept[holding.WHO, 0].node.read("value", 0), float(n)), 1.0, 0.0)}
        return out

    def _by_own(self, goal: Goal, now_=False) -> dict:
        """What a limb goes to that goes with a part of its own figure, its other hand, its head or the hat on that: `{(the part, i): a number or an expression}` as `_in_others` has it, for `figure.Figure.where` to
        have it there as that part then is, whatever this figure is doing. `now_`: at this line of the script."""
        me, at, F = self._itself, goal.at, self.plain
        if not goal.on or not isinstance(at, Follows):
            return {}
        if isinstance(at.of, Part):
            if at.of.figure._itself is not me or at.of.still or at.of.name == goal.on or not F.own_part(at.of.name):
                return {}
            part, far = F.by_its_hand(at.of.name) or (at.of.name, (0.0, 0.0, 0.0))
            if part == goal.on:
                raise ValueError(f"{goal.on}: a hand goes round the other wrist, not its own")
            off = [float(a + b) for a, b in zip(getattr(at, "off", (0.0, 0.0, 0.0)), far)]
            return {(part, k): v for k, v in zip(("has", *range(9), "itself"), (1.0, *off, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0))}
        if not hasattr(at.of, "get_center"):
            return {}
        one, of = self._turns_with(goal)
        out = {}
        for n, (f, part) in enumerate([] if of is None else of.hands, 1):
            if f() is not me or me._puts(part) or not F.own_part(part) or now_ and of.who_now() != n:
                continue
            if now_:
                size, lies = float(np.linalg.norm(self._stands_at()[0][:, 0])), holding.pose(tuple(now([of._value(n, holding.IN, i) for i in range(7)], "how a thing lies on a figure")))
                p, has = holding.moved(lies, of.middle(at.of)), 1.0
            else:
                size, lies = X.sqrt(sum(me.node.read_world(i) ** 2 for i in range(3))), of._pose(holding.IN)
                p, has = of.seen(lies, at.of), X.where(X.eq(of.kept[holding.WHO, 0].node.read("value", 0), float(n)), 1.0, 0.0)
            out |= {(part, k): v for k, v in zip(("has", *range(3)), (has, *(x / size for x in p)))}
        return out

    def _turns_with(self, goal: Goal) -> tuple:
        """What is turned as what a hand has hold of is, and what is known of that as a thing in hands (`holding.Held`), if it is one."""
        thing = goal.at.of
        if isinstance(goal.at, Meets):
            return None, None
        if isinstance(thing, Part):
            still = self._looks_back(goal.at)
            return thing.figure._part(thing.name, still) if still else thing, None
        one = next((m for m in thing.get_family() if m.node is not None and not getattr(m, "submobjects", ())), thing)
        of = holding.held(thing)
        return one, of if of is not None and of.hands else None

    def _stands_then(self, second: float) -> tuple:
        """The same at a second of the act that is being worked out: a walk of it in the same play may have brought it elsewhere by then."""
        return self._stands_in(None if self._when is None else self._when.play, 0.0 if self._when is None else self._when.seconds(second))

    def _stands_in(self, play, t: float) -> tuple:
        """The same at a second of a play."""
        walks = sorted(((w._during[1], w) for w in self._itself._walks if play is not None and w._during[0] == play), key=lambda w: w[0])
        return next((w.stands(t - later) for later, w in reversed(walks) if later <= t), None) or (walks[0][1].stood if walks else self._stands_at())

    @contextlib.contextmanager
    def _as_at(self, second: float | None):
        """While it is asked as if it stood where it does at that second of the act that is being worked out, and all others as they do by then."""
        was = self._then
        if second is not None:
            self._then = None
            self._then = self._stands_then(second)
        try:
            with self._others_as_at(second):
                yield
        finally:
            self._then = was

    @contextlib.contextmanager
    def _others_as_at(self, second: float | None):
        """While others are asked as they stand at that second of its act, by what acts and walks of theirs in the same play have done with them until then (`_meanwhile`)."""
        was = _OTHERS[0]
        if second is not None:
            _OTHERS[0] = None if self._when is None or self._when.play is None else (self, self._when, round(self._when.seconds(second), 4))
        try:
            yield
        finally:
            _OTHERS[0] = was

    def _meanwhile(self, when, still=False, body: bool = False, until: float = 0.0) -> tuple:
        """How its rig stands all through the play of another figure's act, by what acts and walks of it beside that do with it: the rig, a row for each of the play's seconds `there`, `LOOKS_AT_OTHERS` a second, as long as those last or `until` a later one. `body`: asked for where its body goes,
        so that the other act isn't worked out anew for what its hands and its face do otherwise."""
        by = when.others_of(self)
        walks = sorted(((w._during[1], w) for w in self._itself._walks if w._during[0] == when.play), key=lambda w: w[0])
        there = np.arange(int(np.ceil(max([until, *(w.seconds(w.act()._whole) for w in by), *(later + w.lasts for later, w in walks)]) * LOOKS_AT_OTHERS)) + 1) / LOOKS_AT_OTHERS
        for w in by:
            when.goes_by(w, "body", LOOKS_AT_OTHERS, lambda c: c[0] in ("hips", "chest", "head", "gaze"), .02) if body else when.goes_by(w, "all", LOOKS_AT_OTHERS)

        def stand():
            was, _OTHERS[0] = _OTHERS[0], None  # what it is on or looks at is where it is at this line of the script
            try:
                values = self._starts([])
                values = {c: np.full(len(there), float(v)) for c, v in values.items()}
                for w in by:
                    t = np.array([w.told(s) for s in there])
                    for c, way in w.act()._going.items():
                        if not (c[0] in ("holds", feels.FEELS) or c[0] == "gaze" and c[1] in HAPPENS or isinstance(c[1], tuple) and c[1][0] in ("holds", "hits", "once")):
                            before = values.get(c, self._itself._at_rest(c))
                            values[c] = np.where(t < 0, before, np.asarray(way(np.clip(t, 0.0, w.act()._whole)), float))
                for later, w in walks:  # and its legs, and how its body goes with them
                    for n in w._way.rows:
                        if n[0] != "place":
                            before = values.get(("walk", n), self._turned_now().get(n, 0.0))
                            values["walk", n] = np.where(there < later, before, w.does(n, there - later))
                return self._state_there(still, values, len(there))
            finally:
                _OTHERS[0] = was

        return once((id(self), "rig", still, "meanwhile", id(when), len(there)), stand), there

    def _stands_at(self) -> tuple:
        """Its size and turn, and its place in the scene, at this line of the script."""
        if self._then is not None:
            return self._then
        if _OTHERS[0] is not None and _OTHERS[0][0]._me is not self._me and any(w._during[0] == _OTHERS[0][1].play for w in self._itself._walks):
            (_, when, second), was = _OTHERS[0], _OTHERS
            was[0] = None
            try:
                return self._stands_in(when.play, second)
            finally:
                was[0] = (_, when, second)
        return once((id(self), "stands"), self._stands_there)

    def _stands_there(self) -> tuple:
        return _lies_so(self)

    def _part_now(self, name: str, still=False) -> np.ndarray:
        """Where a part of it is at this line of the script, unrest and breath apart."""
        A, b = self._stands_at()
        return A @ self._bone_now(name, still)[0, :3, 3] + b

    def _bone_now(self, name: str, still=False) -> np.ndarray:
        bone, M = self._frame(name, still)
        return self._state_now(still != "built" and still).matrix(bone) @ M

    def _state_now(self, still=False):
        """How its rig stands at this line of the script, unrest and breath apart."""
        if _OTHERS[0] is not None and _OTHERS[0][0]._me is not self._me and self._acts_beside(_OTHERS[0][1]):
            S, there = self._meanwhile(_OTHERS[0][1], still)
            return Row(S, int(np.abs(there - _OTHERS[0][2]).argmin()))
        return once((id(self), "rig", still), lambda: self._state_there(still))

    def _state_there(self, still, more=None, n: int | None = None):
        values = {c: v for c, v in ({**self._starts([]), **(more or {})} if n is None else more).items() if c[0] != "holds" and not (still and c[0] == "gaze")}
        if still is True:  # where two are joined goes by where they are but for that
            values = {c: v for c, v in values.items() if not (isinstance(c[1], tuple) and len(c[1]) > 1 and isinstance(c[1][1], Goal) and isinstance(c[1][1].at, Meets))}
        _looks_ahead(values)
        values, _ = self._numbered(values)
        values = {("walk", n): v for n, v in self._turned_now().items()} | values
        n = 1 if n is None else n
        return self.plain.rig(self.plain.said(values, n, looks=not still, goes=still is not True), n)

    def _limb_there(self, part, S, reach: float) -> tuple:
        """Of a limb that a hand goes round, on a rig that stands as `S`: its skin within `reach` of the part, and no other, which way it goes there, and where the part is, in the scene."""
        F, (A, b) = self.plain, self._stands_at()
        bone, way, whole = F.limb_round(part.name)
        M = S.matrix(bone)[0] @ self._goes_with(part.name)[1][0]
        size = float(np.linalg.norm(A[:, 0]))
        if whole is None:  # what lies about the arm at rest is of it
            top, tip = (np.asarray(F.rig.bones[F.card.side(F.card.body[k], part.name.split(" ")[0])]["rest"], float)[:3, 3] for k in ("arm", "hand"))
            whole = (top + .6 * (tip - top), tip + .3 * (tip - top), .09 * float(np.linalg.norm(tip - top)))
            elbow = F.elbow_at(S, part.name.split(" ")[0])
            way = way if elbow is None else M[:3, :3].T @ T.unit((M[:3, 3] - elbow)[None])[0]
        tris = self._skin_near(S, M[:3, 3], reach / size, whole)
        return None if tris is None else tris @ A.T + b, T.unit((A @ M[:3, :3] @ way)[None])[0], A @ M[:3, 3] + b

    def _skin_round(self, part, reach: float, own: bool = False) -> np.ndarray | None:
        """The skin within `reach` of a part of it at this line of the script, a shoulder or a hand that somebody has hold of: triangles in the scene; None where nothing is drawn there. `own`: without what hangs before that, a braid over a
        shoulder, hair and what goes with a head it isn't of."""
        A, b = self._stands_at()
        S, at = self._state_now(part.still != "built" and part.still), self._bone_now(part.name, part.still)[0, :3, 3]
        c, B = self.plain.card, self.plain.rig.bones
        first = {b for chain in c.hangs.values() for b in (chain.get("bones", ())[:1] if isinstance(chain, dict) else ())} | {b for b, _ in c.body.get("head", ())[-1:]}
        mine = self._frame(part.name, part.still)[0]
        no = {f for f in first if f in B and f != mine and f not in limbs.above(mine, B)}
        out = self._skin_near(S, at, reach / float(np.linalg.norm(A[:, 0])), {n for n in B if n not in no and not no & limbs.above(n, B)} if own else None)
        return None if out is None else out @ A.T + b

    def _skin_near(self, S, at, reach: float, of: set | tuple | None = None) -> np.ndarray | None:
        """The same in the figure's own space, of a rig that stands so. `of`: the bones of which it is the skin, or the two ends of what it lies about at rest and how far from that at most."""
        F, out = self.plain, []
        for name in F.file.skins.meshes:
            if name in F.card.hidden:
                continue
            P, (sizes, corners, _) = F.file.skins.points(name, S, "cage")[0], F.file.skins.cage(name)
            first = np.repeat(np.cumsum(sizes) - sizes, sizes)
            k = np.arange(len(corners))
            k = k[(k - first > 0) & (k - first < np.repeat(sizes, sizes) - 1)]
            these = np.stack([corners[first[k]], corners[k], corners[k + 1]], 1)
            if of is not None:
                m = F.file.skins.meshes[name]
            if isinstance(of, tuple):
                (p, q, wide), rest = of, F.file.skins.points(name, F._at_rest, "cage")[0]
                along = np.clip((rest - p) @ (q - p) / ((q - p) @ (q - p)), 0, 1)
                much = (np.linalg.norm(rest - p - along[:, None] * (q - p), axis=1) < wide) * 1.0
                these = these[much[these].max(1) > .5]
            elif of is not None:
                mine = np.isin(m.weight_group, [i for i, g in enumerate(m.meta["groups"]) if g in of])
                much = np.bincount(m.weight_point[mine], m.weight[mine], m.n) / np.maximum(np.bincount(m.weight_point, m.weight, m.n), 1e-9)
                if m.n != len(P):
                    much = np.ones(len(P))
                these = these[much[these].max(1) > .5]
            tris = P[these]
            out.append(skin.capped(tris[np.linalg.norm(tris - at, axis=2).min(1) < reach]))
        out = np.concatenate(out) if out else np.zeros((0, 3, 3))
        return out if len(out) else None

    def _feet_now(self, beside=()) -> dict:
        """How far its feet have gone round with a look at this line of the script, `{leg: (x, y, turn)}`. `beside`: acts of it that go on in the same play,
        each with the second of it that this is at."""
        values = {c: v for c, v in self._starts([]).items() if c[0] != "holds"}
        for act, t in beside:
            values |= {c: float(np.asarray(way(np.array([t])))[0]) for c, way in act._ways.items() if c[0] != "holds"}
        if not any(c[0] == "gaze" and isinstance(c[1], tuple) and c[1][0] in ("head", "body") and c[1][1] is not None and v > 1e-6 for c, v in values.items()):
            return {}
        _looks_ahead(values)
        self.plain.said(self._numbered(values)[0], 1, feet=(feet := {}))
        return feet

    def _lies_now(self) -> np.ndarray:
        """And of what hangs from it (`_swung`), as if it had hung there for long."""
        values = {c: v for c, v in self._starts([]).items() if c[0] != "holds"}
        _looks_ahead(values)
        values = self._numbered(values)[0]
        self.plain.said(dict(values), 1, settled=(lies := {}))
        self.plain.said(values, 1, goes=False, hung=lies)
        return np.concatenate([v[0] for v in lies.values()] + [np.zeros(12)])

    def _numbers_now(self, part: int) -> np.ndarray:
        """What its rig says of a part at this line of the script, as `_reads` has it (`rig.reads` asks)."""
        if part >= len(self._itself._parts):
            return self._lies_now()[13 * (part - len(self._itself._parts)):]
        p = list(self._itself._parts.values())[part]
        return record.of_part(self._bone_now(p.name, p.still))[0]

    def _looks_back(self, at) -> bool | str:
        """Whether the part of a figure that a goal is on goes, through what others look at or reach for, by where this figure's head is turned; and so which of its twins
        (`_part`) this one goes by: the one that leaves out its looks, unless what its hands and feet are on goes by this figure too."""
        def reaches(stack, held=False) -> bool:
            seen = set()
            while stack:
                of = stack.pop()
                if not isinstance(of, Follows):
                    continue
                by = holding.held(of.of) if held and hasattr(of.of, "get_center") and not isinstance(of.of, Part) else None
                for f in [of.of.figure] if isinstance(of.of, Part) else [f for ref, _ in by.hands if (f := ref()) is not None] if by is not None else ():
                    if id(f._me) not in seen:
                        seen.add(id(f._me))
                        stack += [g.at for g in _goals(f._said)]
            return id(self._me) in seen  # which a state of the script's shares with the figure itself

        if not reaches([at]):
            return False
        return reaches([g.at for g in _goals(c for c in at.of.figure._said if c[0] != "gaze")], held=True) or "looks"

    def _place(self, goal: Goal, t, turns=False) -> tuple:
        """A goal in the figure's own coordinates at every moment; `turns`: and which way two of its own ways go."""
        at = goal.at
        of = holding.held(at.of) if isinstance(at, Follows) and hasattr(at.of, "get_center") else None
        if of is not None and of.hands:
            p = at.beside(of.seen(of.aside(self._itself, goal.on) if goal.on else of.lies(still="looks"), at.of))
        elif isinstance(at, Follows) and isinstance(at.of, Part) and (still := self._looks_back(at)):
            p = at.beside(at.of.figure._part(at.of.name, still)._stays())
        else:
            p = at(t) if callable(at) else at
        m = [self._itself.node.read_world(i) for i in (0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14)]
        x, y, z, at = m[:3], m[3:6], m[6:9], m[9:]
        cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])  # noqa: E731
        dot = lambda a, b: a[0] * b[0] + a[1] * b[1] + a[2] * b[2]  # noqa: E731
        d, rows = [a - b for a, b in zip(p, at)], (cross(y, z), cross(z, x), cross(x, y))
        size, out = dot(x, rows[0]), []
        if turns:
            one, held = self._turns_with(goal)
            out += goal.at.ways if isinstance(goal.at, Meets) else ()
            for k in ((0, 1, 2), (8, 9, 10)) if one is not None else ():
                v = tuple(one.node.read_world(i) if held is None else one.node.read_world(i, frame=held.node) for i in k)
                out.append(v if held is None else holding.turned(held.aside(self._itself, goal.on)[1], v))
        return tuple(dot(r, v) / size for v in (d, *out) for r in rows)

    def _swung(self) -> dict:
        """How far each bone of what hangs from it is thrown aside: half the chain's length along its way, a
        point on a spring comes after where it would be as it lies by itself, in the scene. So it stays behind as the figure sets out or turns, and swings past as it stops."""
        m = [self._itself.node.read_world(i) for i in (0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14)]
        ways, size = [m[3 * k:3 * k + 3] for k in range(3)], _length(m[:3])
        first, out, at = 13 * len(self._parts), {}, 0
        reads = lambda i: read(ReadTarget(self.rig, "rig_number", P.Translation, first + i, False))  # noqa: E731
        for name, (many, long, _) in self.plain.swinging.items():
            how, long = self.loose[name], .5 * long
            for i in range(many):
                if how is not None:
                    beat = how.frequency * how.slower ** i
                    limit = 1.2 if how.limit is None else how.limit
                    own = [reads(at + k) + long * reads(at + 3 + k) for k in range(3)]
                    places = [m[9 + k] + sum(w[k] * p for w, p in zip(ways, own)) for k in range(3)]
                    late, begun = [self._swings[name, i, k].node for k in range(3)], self._swings[name, i, 3].node
                    for n, to in zip(late, places):
                        write(n, "value", (to, 0.0))
                    late[0]._stepped = begun._stepped = late[1]._stepped = late[2]._stepped = Stepped(functools.partial(_thrown, late, begun, places, beat, how.damping_ratio, 16 * long * size))
                    off = [begun.read("value", 0) * (n.read("value", 0) - to) for n, to in zip(late, places)]
                    aside = [how.inertia * sum(w[k] * off[k] for k in range(3)) / (size * size * long) for w in ways]
                    far = _length(aside) / limit
                    for k in range(3):
                        out["hangs", (name, i, k)] = aside[k] * X.tanh(far) / far
                at += 6
        return out

    def _carried_along(self, items) -> None:
        """What the film has in it, before it is handed over: whether something moves the figure from place to place but its own walks."""
        it = self._itself
        if it.node is None or it._carried:
            return
        for item in items:
            if not getattr(type(item), "_SETS_VALUES", False) and not hasattr(item, "_figure") and any(getattr(m, "_itself", m) is it for x in getattr(item, "mobjects", ()) for m in x.get_family()):
                it._carried = it._unsettled = True
                return
        if any(isinstance(v, X.Expr) for p in ("translation", "rotation", "angle") for v in np.atleast_1d(np.array(it.node.base(p), object))):
            it._carried = it._unsettled = True

    def _ridden(self, told: dict) -> dict:
        """How far chest, head and legs are behind what it is on (`riding.py`): what it sits on, and else what moves it in the scene but its own steps."""
        it, F = self._itself, self.plain
        seats = [(c[1][1], v) for c, v in told.items() if c[0] == "hips" and isinstance(c[1], tuple) and c[1][0] == "on" and isinstance(c[1][1].at, Follows) and hasattr(c[1][1].at.of, "get_center")]
        if not it._carried and not seats or not F.card.body or not _moves(self.alive) and fold(self.alive.node.base("value")[0]) == 0:
            return {}
        node = it.node
        m = [node.read_world(i) for i in (0, 1, 2, 4, 5, 6, 8, 9, 10)]
        ways, size = [m[3 * k:3 * k + 3] for k in range(3)], _length(m[:3])
        gives = np.minimum(4 * self.alive.node.read("value", 0), 1.0)  # a statue gives way to nothing
        rows = [(("seat", id(g.at.of)), self._in_scene(g), v) for g, v in seats]
        if it._carried:  # where its own steps take it is no matter of what carries it
            gone = [it._steps[n].node.read("value", 0) if (n := ("gone", k)) in it._steps else 0.0 for k in "xyz"]
            if it._steps and (above := node.parent) is not None and above.parent is not None:  # its steps are told in what it lies in
                gone = [sum(above.read_world(4 * j + i) * v for j, v in enumerate(gone)) for i in range(3)]
            rows.append((("carried",), tuple(node.read_world(12 + i) - v for i, v in enumerate(gone)), 1.0 - np.minimum(sum(v for _, v in seats), 1.0) if seats else 1.0))
        out = {}
        for key, places, much in rows:
            for part, (beat, ratio) in riding.FOLLOW.items():
                if (key, part) not in it._on:
                    it._on[key, part] = [it._own(ValueTracker(0.0)) for _ in range(4)]
                *late, begun = (v.node for v in it._on[key, part])
                for n, to in zip(late, places):
                    write(n, "value", (to, 0.0))
                step = Stepped(functools.partial(_thrown, late, begun, places, beat, ratio, 16 * F._trunk_long * float(np.linalg.norm(self._stands_at()[0][:, 0])), trails=False))
                for n in (*late, begun):
                    n._stepped = step
                off = [begun.read("value", 0) * (n.read("value", 0) - to) for n, to in zip(late, places)]
                for i, w in enumerate(ways):
                    c = "rides", (part, i)
                    out[c] = out.get(c, 0.0) + gives * much * sum(w[k] * off[k] for k in range(3)) / (size * size)
        if it._carried:  # what is up in its own space, less what was as it was put there
            x, y, z, w = (as_it_begins(v) if isinstance(v, X.Expr) else float(v) for v in map(fold, node.base("rotation")))
            for i, v in enumerate((2 * (x * z - w * y), 2 * (y * z + w * x))):
                out["rides", ("up", i)] = gives * (node.read_world(4 * i + 2) / size - v)
        return out

    def _in_scene(self, goal: Goal) -> tuple:
        """Where what a goal is on is in the scene, at every moment."""
        at, of = goal.at, holding.held(goal.at.of)
        if of is not None and of.hands:
            return at.beside(of.seen(of.lies(still="looks"), at.of))
        if isinstance(at.of, Part):
            return at.beside((at.of.figure._part(at.of.name, still) if (still := self._looks_back(at)) else at.of)._stays())
        return at(X.time())

    # -- what the engine is told -------------------------------------------------------------
    def _write_out(self) -> None:
        """Its program is made for the controls that something is said of, and each is told its value."""
        F, said, t = self.plain, self._said, X.time()
        told = {c: v.node.read("value", 0) for c, v in said.items() if c[0] != "holds"}
        told |= {c: v for c, v in F.stands.items() if c not in told}
        for n, shapes in self._controls.drawings.items():
            others = [told[n, ("drawing", d)] for d in shapes[1:] if (n, ("drawing", d)) in told]
            if others:
                told[n, ("drawing", shapes[0])] = 1.0 - sum(others)
        if _looks_ahead(told):
            told.setdefault(_LIDS, 0.0)
        goes_along = {w[1] for _, w in told if isinstance(w, tuple) and w[0] == "along"}
        its_own = lambda g: isinstance(g.at, Follows) and isinstance(g.at.of, Part) and bool(self._by_own(g))  # noqa: E731  of which the program itself knows where it is
        goals = {g: (0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)[:9 if g in goes_along else 3] if its_own(g) else (0.0, 0.0, 0.0) if g not in goes_along and any(k[1] == "has" and k[0] not in self._controls.hands and v == 1.0 for k, v in self._by_own(g).items() if not isinstance(v, X.Expr)) else self._place(g, t, g in goes_along) for g in dict.fromkeys(_goals(told)) if not isinstance(g.at, str)}
        on = [w[1].at.of for part, w in told if part == "hips" and isinstance(w, tuple) and w[0] == "on" and isinstance(w[1].at, Follows)]
        seats = tuple(dict.fromkeys(n for of in on if (n := getattr(of, "node", None)) is not None and _has_skin(n)))
        for n in self._itself.node.children:
            if n.__dict__.get("cloth") is not None:
                n.cloth.met = seats
        alive = self.alive.node.read("value", 0)
        is_alive = _moves(self.alive) or fold(self.alive.node.base("value")[0]) != 0
        breathing(told, (self._breath_goes(t), alive) if is_alive else None, F.seed)
        lines = [{n: v.node.read("value", 0) for (h, k, n), v in self._lines.items() if (h, k) == track} for track in dict.fromkeys((h, k) for h, k, _ in self._lines)]
        if is_alive:
            b = ("face", ("number", "blink"))
            own = _unrest(F.seed)
            told[b] = np.maximum(told.get(b, 0.0), own[0] * np.minimum(20 * alive, 1.0) * self.blinking.node.read("value", 0) * not_wide(told, self._controls) * (1.0 - told.get(feels.STARES, 0.0)) * math.prod(1 - n["lids"] for n in lines if "lids" in n))
            for c, v in shifts(t, F).items():
                told[c] = told.get(c, 0.0) + alive * v
            size = float(np.linalg.norm(self._stands_at()[0][:, 0]))
            told |= {("gaze", ("wide", w[1])): w[1].wide / size for n, w in [*told] if n == "gaze" and isinstance(w, tuple) and w[0] == "eyes" and isinstance(w[1], Goal) and w[1].wide}
            told |= {("gaze", ("sway", k)): alive * v for k, v in enumerate(sways(t, F.seed))} | {("gaze", ("dart", k)): alive * v for k, v in enumerate(own[1:])}
            own = [("gaze", ("sway", 0)), ("gaze", ("sway", 1)), ("gaze", ("sway", 2)), *calmed(shifts(t, F))]
        else:
            own = ()
        for line in lines:
            if line:
                speaks(told, line, own, self._controls.shapes["mouth"])
        feels.given(told, t, F.seed)
        if is_alive:
            held_faces(told, t, F.seed, alive)
        told |= {("walk", n): v.node.read("value", 0) for n, v in self._steps.items() if n[0] != "gone"}
        # The program knows a goal by its number, so that one made for a scene serves wherever its goals are.
        told |= self._swung() | self._ridden(told)
        drives.give(self, told)
        own = {g: self._by_own(g) for g in goals}
        for g, its in own.items():
            g.own = tuple(dict.fromkeys(part for part, _ in its if part not in self._controls.hands))
        over = {g: _numbered_as(g) for g in goals}
        names = {id(o.at): f"{'point' if o.point else 'goal'} {i}" for i, o in enumerate(over.values())}
        inputs = {_with(c, over): X.lift(v) for c, v in told.items()} | {("place", (over[g], i)): X.lift(v) for g, p in goals.items() for i, v in enumerate(p)} | {("place", (over[g], *k)): X.lift(v) for g in goals if g in goes_along for k, v in self._in_others(g).items()} | {("place", (over[g], *k)): X.lift(v) for g, its in own.items() for k, v in its.items()}
        at = self._itself.node
        for n, w in {(n, w[:2]): None for n, w in inputs if isinstance(w, tuple) and w[0] == "half" and at is not None}:  # a thing's size along the figure's own ways
            R = np.array([[at.read_world(4 * j + i) for i in range(3)] for j in range(3)], object)
            told_ = [inputs.get((n, (*w, i)), X.lift(0.0)) for i in range(3)]  # nothing is said of the depth of a flat one
            inputs |= {(n, (*w, i)): X.lift(x) for i, x in enumerate(_along(R, told_))}
        called = {c: _called(c, names) for c in inputs}
        order = sorted(inputs, key=called.get)
        stands = {_with(c, over) for c in F.stands}
        parts = {n: (*self._frame(p.name, p.still), p.still != "built" and p.still) for n, p in self._parts.items()}

        rests = bool(self._clothes)  # they are worked out from its rest on

        def make():
            # At rest it is as its file has it, which is what its clothes were made on: how it stands is told.
            at_rest = {c: self._at_rest(c) if c[0] not in ("place", "hangs", "walk") and c not in stands else 0.0 for c in order}
            lies, body = {}, [c for c in order if c[0] != "hangs" or c[1][0] in F.card.hangs]

            on_the_way = (lambda out, k: F.on_the_way(out, k[_REST])) if rests else lambda out, k: out

            def state(k):
                S = F.rig(on_the_way(F.said({c: k[called[c]] for c in order}, 1, settled=lies), k), 1)
                if len(body) < len(order):  # what an arm comes after is the body before that goes for any hand: the thing that it is for may be in the other one
                    F.said({c: k[called[c]] for c in body}, 1, goes=False, hung=lies)
                return S

            R = record.Recording(F, {called[c]: at_rest[c] for c in order} | ({_REST: 1.0} if rests else {}), state, self.meshes, parts, more=lies, still={w: lambda k, goes=w is not True: F.rig(on_the_way(F.said({c: k[called[c]] for c in body}, 1, looks=False, goes=goes), k), 1) for w in ("looks", True)})
            fields, readings = R.fields()
            return record.program_bytes(fields), fields["inputs"], readings, R.leans, R.grows

        program, asks, readings, leans, grows = _kept("program", (F.file.key, [called[c] for c in order], self.meshes, [(n, b, M.tolist(), still) for n, (b, M, still) in parts.items()], rests), make)
        for i, (n, part) in enumerate(self._parts.items()):
            if n in leans:
                part.node.skew = tuple(self._reads(i)[10:])
            part.node.scale = tuple(self._reads(i)[7:10]) if n in grows else (1.0, 1.0, 1.0)  # so that a lamp on it can say how much light it gives
        by = {repr(called[c]): v for c, v in inputs.items()} | {repr(_REST): X.lift(1.0)}
        self.rig.program = program
        self.rig.values = {i: by[n] for i, n in enumerate(asks)}
        self.rig.rest = asks.index(repr(_REST)) if rests else None
        self.rig.readings = tuple((n, count, tuple(sorted(waits))) for n, count, waits in readings)


#: From a wrist to the middle of what the hand has, by the length of its arm, and how far under their shoulders two hand each other a thing at the most.
PALM, LOW = .20, .60


def _apart_by(far: float, a: float, b: float, low: float) -> tuple[float, float]:
    """Of two that are `far` apart, a place that is `a` from the one and `b` from the other: how far along the way between them it is and how far off that. Where that would be further off than `low`, the place that is so far off and
    whose ways to them go as `a` to `b`; where they are further apart than both, one on the way, `a` along it."""
    if far >= a + b:
        return a, 0.0
    along = (far * far + a * a - b * b) / (2 * max(far, 1e-9))
    off = math.sqrt(max(a * a - along * along, 0.0)) if along < a else math.inf
    between = lambda x: min(max(x, .2 * far), .8 * far)  # noqa: E731  of two so near that the one reaches past the other no place is so far from both
    if off <= low and abs(a - b) < far:
        return between(along), off
    k = (a / b) ** 2  # along ** 2 + low ** 2 = k * ((far - along) ** 2 + low ** 2)
    if abs(k - 1) < 1e-6:
        return far / 2, low
    root = max((k * far) ** 2 - (k - 1) * (k * far * far + (k - 1) * low * low), 0.0)
    return between((k * far - math.sqrt(root)) / (k - 1)), low


#: How far in to its body the fingers point of a hand that goes round a limb, for one length straight on from its shoulder.
INWARD = .35
#: How little it slides along that from where it is told to be (`grasp.Task.away`).
STAYS_THERE = 1.5

class Part(Owner):
    """What goes with a part of a figure; what is added to it lies there and goes with it, until a hand takes it (`rig.holding.Worn`)."""

    in_world = True

    def __init__(self, node, name: str, still=False):
        self.name, self.still = name, still
        super().__init__(node)

    @property
    def figure(self) -> Figure:
        return next(f for p in self._parents.values() if isinstance(f := p(), Figure))

    def __repr__(self) -> str:
        return f"<{self.figure!r}[{self.name!r}]>"

    def _of(self) -> Figure | None:
        """The figure whose node holds it, that of a copy for a copy's."""
        of = getattr(self.node.parent, "_acts", None)
        return None if of is None else of()

    def _member_groups(self, member, groups: list) -> list:
        """What is added to it stands where the figure does, whose node holds the part and is no owner of it."""
        groups = super()._member_groups(member, groups)
        return groups if (f := self._of()) is None else to_scene(f, frame_of(f).map_groups(groups))

    def _member_edits(self, member, edits: list, own: list) -> list:
        above, f = [], self._of()
        while f is not None:
            above += [(L, [0.0, 0.0, 0.0]) for L in parts(f.node)]
            f = owner_of(f)
        return edits + own + above

    def skin(self, way, by=(0.0, 0.0, 0.0)) -> tuple:
        """Where its skin is, as what is added to it is placed: from its own middle, `by` beside that, as far as the skin goes that `way`, to the figure's left, back and up as it stands at rest: `girl["head"].skin((1, 0, 0), by=(0, 0, .1))`. So a scarf,
        a badge or a plaster lies on it: `girl["head"].add(plaster.move_to(girl["head"].skin((.5, -1, 0), by=(0, 0, .08))))`."""
        f, way, by = self.figure._itself, np.asarray(way, float), np.asarray(by, float)
        if way.shape != (3,) or not np.linalg.norm(way) > 1e-9:
            raise ValueError(f"skin: a way is three numbers, to the figure's left, back and up, not all of them 0, and not {way.tolist()!r}")
        way, M = way / np.linalg.norm(way), np.asarray(f._bone_now(self.name, self.still)[0], float)
        low, high = f.plain.size
        tris = f._skin_near(f._state_now(self.still != "built" and self.still), M[:3, 3], .25 * float(max(high - low)) + float(np.linalg.norm(by)))
        far = None if tris is None else skin.farthest((tris - M[:3, 3]) @ np.linalg.inv(M[:3, :3]).T, by, way)
        if far is None:
            raise ValueError(f"skin: that way from {self!r}{'' if not by.any() else ' and so far beside it'} there is no skin")
        return tuple(round(float(v), 5) for v in by + far * way)

    def _wears(self, got=None) -> tuple | None:
        """Whose part it is, how that is called, and how large the figure is, for a thing on it that a hand takes; what is then known of that (`got`) is the figure's to go by."""
        f = self.figure._itself
        if self.still:
            return None
        for k in () if got is None else got.values:
            f._value(("holds", (got, *k)))
        f._unsettled = True
        return f, self.name, float(np.linalg.norm(f._stands_at()[0][:, 0]))

    def get_center(self):
        """Where it is at this line of the script; of its `.live`, at every moment of the film."""
        if is_view(self) and not self._vs.captured:
            return point(self._real._stays())
        f = self.figure._itself
        return (f._me.of() or f)._part_now(self.name)  # what stands for the figure in the script's account may not know yet all that has been said of it

    def _world_now(self) -> np.ndarray:
        """How it stands in the scene at this line of the script, 4 x 4: for what reads its `_stays` there."""
        f = self.figure._itself
        A, b = (f := f._me.of() or f)._stands_at()
        M = np.array(f._bone_now(self.name, self.still)[0], float)
        M[:3] = A @ M[:3]
        M[:3, 3] += b
        return M

    def _stays(self) -> tuple:
        """And at every moment, for who goes on being on it (`words.Follows`)."""
        return tuple(self.node.read_world(i) for i in (12, 13, 14))


def _gripped_so(plain, side: str, ways, tris, at, still: bool, elbow, weight, down, heavy: float, away: float, beside, free: float, reach=None, flat=(), later=None, stays=False, other=None, what=None, leaves=None, tips=None, slides=False):
    """`grasp.found` for one of a figure's hands, kept between runs."""
    tris, at, elbow, weight, down, beside, other, leaves, tips = (None if v is None else np.round(v, 7) for v in (tris, at, elbow, weight, down, beside, other, leaves, tips))
    later, heavy, reach = None if later is None else later.rounded(), round(heavy, 6), None if reach is None else tuple(round(float(v), 6) for v in reach)
    keys = [None if v is None else hashlib.sha256(np.asarray(v, float).tobytes()).hexdigest() for v in (tris, at, elbow, weight, down, beside, other, leaves, tips)] + [None if later is None else hashlib.sha256(later.bytes()).hexdigest(), what, slides]
    return _kept("grip", (plain.file.key, side, ways, still, stays, free, heavy, away, reach, flat, *keys),
                 lambda: grasp.found(plain.hand(side), ways, tris, at, still, elbow, weight, down, heavy, away, beside, free, reach, flat, later, stays, other, what, leaves, tips, slides), GRIPS)


def _by_joints(hand: str, joints) -> tuple:
    """A hand by how its fingers are, as an act knows it that begins there."""
    return hand, tuple(sorted((*k[1][1:], round(float(v), 9)) for k, v in joints.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == "joint" and abs(v) > 1e-9))


def _is_mouth(goal) -> bool:
    """Whether a hand goes to a mouth there, its own or another's."""
    return isinstance(goal.at, str) and goal.at == "mouth" or isinstance(goal.at, Follows) and isinstance(goal.at.of, Part) and goal.at.of.name == "mouth"


def _on_whose_side(left, there) -> float:
    """What it costs that the part of a thing which is `left` to who is given it is not on the way to that one, `there`."""
    much = float(np.linalg.norm(left))
    return TO_WHOM * (min(much, 1.0) - float(left @ there) / max(much, 1.0))


def _turned_back(shoulder, out, up, long, dear, which, balls, lines, q, back, toward, behind, other=-1, counts=1.0) -> tuple:
    """A row of `arms.Places` from a thing's own place `q` there, turned back by what that is turned."""
    return ((shoulder - q) @ back, out @ back, up @ back, long, dear, which, np.concatenate([(balls[:, :3] - q) @ back, balls[:, 3:]], 1),
            np.concatenate([(lines[:, :3] - q) @ back, lines[:, 3:6] @ back, lines[:, 6:]], 1), np.asarray(toward, float) @ back, behind @ back, other, counts)


def _camera_now(f):
    """Where the camera of a figure's scene stands at this line of the script, None where it has none that stands in space."""
    from palladion.three_d.camera import Camera
    from palladion.timeline.scene import scenes

    node = f.node
    while node.parent is not None:
        node = node.parent
    camera = next((c for s in scenes() if s.core.root is node and isinstance(c := s.__dict__.get("_camera_handle"), Camera)), None)
    try:
        return None if camera is None else np.asarray(camera._stands_now(), float)
    except (TypeError, ValueError, NotImplementedError, AttributeError):
        return None


def _least_turn(a, b) -> np.ndarray:
    """The least rotation that has one way look the other."""
    a, b = (np.asarray(v, float) / np.linalg.norm(v) for v in (a, b))
    axis, c = np.cross(a, b), float(a @ b)
    if np.linalg.norm(axis) < 1e-9:
        axis = np.eye(3)[int(np.abs(a).argmin())] if c < 0 else np.array([1.0, 0, 0])
        axis = axis - axis @ a * a if c < 0 else axis
    return T.from_axis(axis[None] / np.linalg.norm(axis), np.array([math.atan2(float(np.linalg.norm(np.cross(a, b))), c)]))[0]


def _wound_up(way, by: float) -> np.ndarray:
    """Which way that looks before the hit which then looks a `way`, both as the figure has front and up: a hammer's face to the front where it comes down, up where it goes to a wall."""
    back = np.array([0.0, -.7, .7])
    back = back - back @ way * way
    return math.cos(by) * way + math.sin(by) * T.unit((back if np.linalg.norm(back) > .1 else np.array([0.0, 0.0, 1.0]))[None])[0]


class _Stands(tuple):
    """What a figure is told at a second of an act, how it stands, and where it wants its hands. `at`: where in the scene it is then."""

    at = None


def _same(a, b) -> bool:
    return a is b if a is None or b is None else np.array_equal(a, b)


def _both_ids(thing) -> set:
    """The members of a thing, as its author has them and as this line of the script does, by `id`."""
    state = _script()
    return {id(m) for h in (thing, *(() if state is None else (state.state(thing),))) for m in h.get_family()} if hasattr(thing, "get_family") else set()


class _Clears:
    """Has the arms of an act go round what stands about its figure and not through that (`clear`): a hand by a place more on its way (`hands`), an elbow by a side that it goes out to (`elbows`). `left` says what is left of it."""

    def __init__(self, figure: Figure, plain, start, through, late, begins, about, ends: float):
        self.figure, self.plain, self.start, self.late, self.about, self.ends = figure, plain, start, late, about, ends
        self.begins = {t[0] if isinstance(t, tuple) else t: b for t, b in (begins or {}).items()}
        F = figure.plain
        self.hands_ = [h for h in figure._controls.hands if F.hand(h.split(" ")[0]) is not None]
        size = float(np.linalg.norm(figure._stands_at()[0][:, 0]))
        self.hand, self.arm, self.thick = figure._hand_long(), size * sum(F._arm_long("left")), size * F.arm_thick
        self.t = np.linspace(0.0, ends, max(int(ends * clear.RATE), 1) + 1)
        self.fine = np.interp(np.arange(4 * (len(self.t) - 1) + 1) / 4, np.arange(len(self.t)), self.t)  # a board is thinner than a hand goes from one look to the next
        self.about = [(m, box.along(self.fine) if isinstance(box, clear.Moving) else box) for m, box in about]
        self.lies = {(of, hand): there for (hand, _), (of, there) in reversed(figure._taken_at.items())}
        self.foreseen, self.seen = figure._foresees(plain, start, through), {}

    def _looks(self, hand: str) -> list:
        """The way of an arm through the act as the poses now are: where its shoulder, its elbow, its wrist and its first finger joints are, and which way the other shoulder is."""
        if not self.seen:
            self.seen = {h: [np.stack([np.interp(self.fine, self.t, v[:, i]) for i in range(3)], 1) for v in ways] for h, ways in self.foreseen.arms(self.hands_, self.t, self.lies).items()}
        return self.seen[hand]

    def _on(self, says, hand: str):
        return next((k[1][1] for k, v in says.items() if k[0] == hand and isinstance(k[1], tuple) and k[1][0] == "on" and v > .5), None)

    def _hangs(self, says, hand: str) -> bool:
        return says.get((hand, ("off",)), 0.0) > .5 or (g := self._on(says, hand)) is not None and g.at == f"{hand.split(' ')[0]} side"

    def _comes(self, hand: str) -> list:
        """When it is somewhere that a pose says: `[(the second, the pose's)]`."""
        return sorted((self.late(hand, u), u) for u, says in self.plain.items() if self._hangs(says, hand) or self._on(says, hand) is not None)

    def _told_on(self, hand: str) -> set:
        """Those on whom a hand of it is told to be at some time of the act: they are in the way of it only as it comes and goes (`_round_who`)."""
        goals = (self._on(says, hand) for says in (self.start, *self.plain.values()))
        return {id(g.at.of.figure._itself._me) for g in goals if g is not None and isinstance(g.at, Follows) and isinstance(g.at.of, Part)}

    def _elsewhere(self, hand: str) -> list:
        """What is in its arm's way all the while."""
        told = self._told_on(hand)
        return [(m, box) for m, box in self.about if not isinstance(m, Figure) or id(m._me) not in told]

    def _round_who(self, hand: str, done: set) -> tuple | None:
        """The place by which a hand comes to somebody, or goes from them, whom it would go through on the straight way there, as to a far shoulder: one along the arm as it then lies on them, which is a way that is clear of
        them for the hand too. As `_worst` has it."""
        told, comes = self._told_on(hand), self._comes(hand)
        if not told:
            return None
        shoulder, elbow, wrist, tip, _ = self._looks(hand)
        lateness, stands = self.late(hand, 1.0) - 1.0, [(0.0, None), *comes]
        on = lambda u: g.at.of.figure._itself._me if (g := self._on(self.start if u is None else self.plain[u], hand)) is not None and isinstance(g.at, Follows) and isinstance(g.at.of, Part) else None  # noqa: E731
        for before, after in itertools.pairwise(stands):
            for there, leaves_it in ((after, False), (before, True)):
                who = on(there[1])
                if who is None or who is on((before if there is after else after)[1]) or (there[1], leaves_it) in done:
                    continue
                done.add((there[1], leaves_it))
                those = [box for m, box in self.about if isinstance(m, Figure) and m._me is who]
                sets_out = max(self._leaves(hand, after, before[0], wrist, []), before[0])
                a, b = self._row(sets_out), self._row(after[0])
                k, other = (b, a) if there is after else (a, b)
                if not those or b - a < 4:
                    continue
                lies = [clear.still(box, k) for box in those]
                deep = lambda p, lies=lies: max(float(clear.depth(p, box)[0].max()) for box in lies)  # noqa: E731
                way = max(float(clear.depth(p, clear.some(box, slice(a, b + 1)))[0].max()) for box in those for p in (wrist[a:b + 1], .5 * (wrist[a:b + 1] + tip[a:b + 1])))
                arm = np.concatenate([clear.along(p[None], q[None], np.linspace(0, 1, 9))[0] for p, q in ((elbow[k], wrist[k]),)])
                if way <= max(deep(arm), 0.0) + clear.GIVES * self.hand:
                    continue
                goes = lambda p: deep(np.concatenate([clear.along(x[None], y[None], np.linspace(0, 1, 16))[0] for x, y in ((wrist[other], p), (p, wrist[k]))]))  # noqa: B023, E731
                shares = np.linspace(.15, 1.0, 12)
                tries = wrist[k] + shares[:, None] * (elbow[k] - wrist[k])
                costs = [goes(p) for p in tries]
                i = int(np.argmin(np.maximum(costs, 0.0) + .02 * self.hand * shares))
                if costs[i] > way - clear.GIVES * self.hand:
                    continue
                far = [np.linalg.norm(tries[i] - wrist[before_]) for before_ in (a, b)]
                share = min(max(far[0] / max(sum(far), 1e-9), .3), .7)
                at = self.fine[a] + (self.fine[b] - self.fine[a]) * share - lateness
                if at > 0:
                    return [(round(float(at), 4), tries[i], True)], None
        return None

    def hands(self) -> None:
        for hand in self.hands_:
            done: set = set()
            while (found := self._round_who(hand, done)) is not None:
                self._goes_by(hand, *found)
            for _ in range(5):
                if (found := self._worst(hand)) is None:
                    break
                self._goes_by(hand, *found)

    def _goes_by(self, hand: str, by_way: list, home) -> None:
        self.seen = {}
        for u, p, passes in by_way:
            goal = Goal(tuple(float(v) for v in p), hand)
            goal.passes = passes
            self.plain[u] = {c: v for c, v in self.plain.get(u, {}).items() if c != (hand, ("off",)) and not (c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on")} | {(hand, ("on", goal)): 1.0}
        if home is not None:
            self.plain[home] = {(hand, ("off",)): 1.0, **self.plain.get(home, {})}

    def _worst(self, hand: str) -> tuple | None:
        """The places by which a hand goes round what it is deepest in on its way, `[(a pose's second, the place, whether it only passes)]`, and when it hangs down again; None if it is in nothing that it can go round."""
        _, _, wrist, tip, _ = self._looks(hand)
        fine, comes, worst, clears = self.fine, self._comes(hand), None, clear.CLEAR * self.hand
        lateness = self.late(hand, 1.0) - 1.0
        for ends, (_, goes) in itertools.product(((wrist,), (wrist, tip)), self._elsewhere(hand)):
            if worst is not None and len(ends) == 2:  # first where the hand itself goes, since its fingers may be told to be there
                break
            deep = np.max([clear.depth(p, goes)[0] for p in ends], 0)
            runs = clear.stretches(deep > 0)
            for n in range(len(runs) - 1, 0, -1):  # in and out again on one way from pose to pose is one way through it
                if not any(fine[runs[n - 1][1]] - .04 < v < fine[runs[n][0]] + .04 for v, _ in comes):
                    runs[n - 1:n + 1] = [(runs[n - 1][0], runs[n][1])]
            outside = np.flatnonzero(clear.depth(wrist, goes)[0] < 0)
            for i, j in runs:
                k = i + int(deep[i:j + 1].argmax())
                box = clear.still(goes, k)
                if i == 0 or worst is not None and deep[k] <= worst[0]:
                    continue  # it is in there as the act begins
                there = [u for v, u in comes if fine[i] - .04 < v < fine[j] + .04 and (self._hangs(self.plain[u], hand) or not self._on(self.plain[u], hand).passes)]
                if not all(self._hangs(self.plain[u], hand) for u in there):
                    continue  # it is told to be there
                before, after = max((e for e in comes if e[0] < fine[k]), default=(0.0, None)), min((e for e in comes if e[0] > fine[k]), default=(math.inf, None))
                says = self.start if before[1] is None else self.plain[before[1]]
                hung = self._hangs(says, hand) or self._on(says, hand) is None
                a, b = max(outside[outside < i], default=0), min(outside[outside > j], default=len(fine) - 1)
                beside = [wrist[a]] if not outside[outside > j].size else [wrist[a], wrist[b]]
                shift = clear.way_out(np.concatenate([p[i:j + 1] for p in ends]), box, clears, np.array(beside))
                near = shift is not None and np.linalg.norm(shift) < 4 * self.hand
                leaves = math.inf if after[1] is None else self._leaves(hand, after, before[0], wrist, [])
                if there or fine[j] <= leaves:  # it hangs or stays there, and it is its body that brings it into that
                    since, until = (there[0], fine[j]) if there else (round(float(fine[i]) - lateness, 4), fine[j])
                    if not near or not there and (not hung or since < before[0] + .1 or since <= 0):
                        continue
                    home = round(float(until) + .5, 4)
                    ends_so = until < fine[-1] - .05 and not any(since < v <= home for v, _ in comes)
                    worst = deep[k], [(since, wrist[k] + shift, False)], home if ends_so else None
                    continue
                if near:
                    by_way = [wrist[k] + shift]
                elif shift is None and len(beside) == 2:  # from one side of it to another: round the edge
                    by_way = round_box(wrist[a], wrist[b], *box, clear=clears)
                    if len(by_way) == 2 and np.linalg.norm(by_way[1] - by_way[0]) < 2 * self.hand:  # round a board by one place, if one is enough
                        one = [m for m in (by_way.mean(0), *by_way) if clear.depth(np.concatenate([clear.along(p[None], q[None], np.linspace(0, 1, 24))[0] for p, q in ((wrist[a], m), (m, wrist[b]))]), box)[0].max() < 0]
                        by_way = one[:1] or by_way
                    way = np.array([wrist[a], *by_way, wrist[b]])
                    if np.linalg.norm(np.diff(way, axis=0), axis=1).sum() - np.linalg.norm(wrist[b] - wrist[a]) > 1.5 * self.arm:
                        continue
                else:
                    continue
                leaves = self._leaves(hand, after, before[0], wrist, by_way)
                if after[0] - leaves < .3:
                    continue
                far = np.cumsum(np.linalg.norm(np.diff([wrist[self._row(before[0])], *by_way, wrist[self._row(after[0])]], axis=0), axis=1))
                times = [min(max(leaves + (after[0] - leaves) * min(max(f / far[-1], .3), .75), before[0] + .12), after[0] - .12) - lateness for f in far[:len(by_way)]]
                if len(by_way) and times[0] > 0:
                    worst = deep[k], [(round(float(u), 4), p, True) for u, p in zip(times, by_way)], None
        return None if worst is None else worst[1:]

    def _row(self, t: float) -> int:
        return int(np.abs(self.fine - t).argmin())

    def _leaves(self, hand: str, comes: tuple, before: float, wrist, by_way) -> float:
        """When a hand sets out that comes somewhere at a second, the last of the places on its way it goes by."""
        if comes[1] in self.begins:
            return max(float(self.begins[comes[1]]), before)
        far = np.linalg.norm(np.diff([wrist[self._row(before)], *by_way, wrist[self._row(comes[0])]], axis=0), axis=1).sum()
        return max(comes[0] - .32 - .38 * min(far / self.arm, 2.0), before)

    def elbows(self) -> None:
        """And the arms behind them."""
        figure, plain, moved = self.figure, self.plain, False
        for hand in self.hands_:
            rests, tried = self._rests_on(hand), set()
            about = [(m, box) for m, box in self._elsewhere(hand) if id(m) not in rests]
            for _ in range(6 if about else 0):
                shoulder, elbow, wrist, tip, over = self._looks(hand)
                bars = self._held_bars(about, wrist, tip)
                deep = np.max([clear.arm_in(shoulder, elbow, wrist, [box], self.thick) * ~bars.get(id(box), np.zeros(1, bool)) for _, box in about], 0)
                runs = [k for i, j in clear.stretches(deep > clear.GIVES * self.hand) if (k := i + int(deep[i:j + 1].argmax())) not in tried]
                if not runs:
                    break
                tried.add(k := max(runs, key=lambda k: deep[k]))
                at = float(self.fine[k])
                u = min((u for u in plain if u > 0 and abs(self.late(hand, u) - at) < .2), key=lambda u: abs(self.late(hand, u) - at), default=round(max(at, .01), 4))
                if figure._elbow_told(hand, u, plain, self.start):
                    continue
                by, goes, _ = clear.goes_round(shoulder[k], elbow[k], wrist[k], [clear.still(box, k) for _, box in about if id(box) not in bars or not bars[id(box)][k]], self.thick, self.hand, np.array((0.0, 0.0, 1.0)), over[k])
                if abs(by) < .05:
                    continue
                plain[u] = {**plain.get(u, {}), **figure._elbow_out(hand, self.foreseen.then(self.late(hand, u), self.lies)[1], goes - shoulder[k])}
                figure._elbows.add((hand, u))
                self.seen, moved = {}, True
        if moved:
            figure._elbows_home(plain, self.start)

    def _held_bars(self, about, wrist, tip) -> dict:
        """When a hand is at a bar, a handle, a rail, a rope, by the boxes that are of it: the arm behind it is near that too, as it has to be, and doesn't go out for it. Another post of the same fence is in its way as anything is."""
        out = {}
        for bar in clear.joined([(id(m), box) for m, box in about if not isinstance(m, Figure) and np.sort(box[2])[1] < .5 * self.hand], .1 * self.hand):
            at = np.max([clear.depth(wrist + s * (tip - wrist), box, self.thick)[0] for box in bar for s in (0.0, .5, 1.0, 1.5)], 0) > 0
            out |= {id(box): at for box in bar}
        return out

    def _rests_on(self, hand: str) -> set:
        """The members of what the elbow of a hand rests on at some time of the act, which finds its own way over that (`leaning`)."""
        name = f"{hand.split(' ')[0]} elbow"
        return {i for says in (self.start, *self.plain.values()) for c, v in says.items() if c[0] == name and isinstance(c[1], tuple) and c[1][0] == "against" and v for i in _both_ids(getattr(getattr(c[1][1], "at", None), "of", None))}

    def left(self) -> None:
        """Says what an arm still goes through, but for what its hand is told to be at."""
        self.seen = {}
        for hand in self.hands_:
            goals = [g for g in (self._on(says, hand) for says in (self.start, *self.plain.values())) if g is not None]
            told = self._rests_on(hand) | {i for g in goals if isinstance(g.at, Follows) for i in _both_ids(g.at.of)}
            shoulder, elbow, wrist, tip, _ = self._looks(hand)
            worst = None
            for m, box in self._elsewhere(hand):
                if id(m) in told:
                    continue
                outside, own = clear.depth(wrist, box)[0], min(.5 * self.hand, .6 * float(box[2].min()))
                deep = np.maximum(np.maximum(outside, clear.depth(tip, box)[0]), clear.arm_in(shoulder, elbow, wrist, [box], self.thick) - self.thick)
                k = int(deep.argmax())
                if deep[k] > own and (worst is None or deep[k] > worst[0]):
                    worst = float(deep[k]), m, float(self.fine[k])
            if worst is not None:
                warnings.warn_explicit(clear.InTheWayWarning(
                    f"{self.figure._itself!r}: its {hand.split(' ')[0]} arm goes through {worst[1]!r} at {worst[2]:.2g} s, {worst[0]:.2g} deep in it. Have the hand go somewhere else or by another place, `\"by\"`, or the figure stand "
                    "further from that; `figure.keep_off(None)` has its arms go through things"), clear.InTheWayWarning, *call_site())


class _Asked:
    """The ways through poses, as an act is worked out: it asks for those of the same poses again and again. They hold as long as every place that was asked for them is where it was."""

    def __init__(self, figure: Figure, make):
        self.figure, self.make, self.kept = figure, make, {}

    def __call__(self, keys) -> dict:
        key = tuple((t, tuple(says.items())) for t, says in keys.items())
        for asked, ways in self.kept.get(key, ()):
            if all(_same(ask(*of), was) for ask, of, was in asked):
                return dict(ways)
        asked = []

        def told(ask):
            def there(*of):
                got = ask(*of)
                asked.append((ask, of, None if got is None else np.array(got, float)))
                return got

            return there

        f = self.figure
        ways = self.make(keys, told(f._place_here), told(f._there_here))
        self.kept.setdefault(key, []).append((asked, ways))
        return dict(ways)


class _Ahead:
    """How a figure stands at the seconds of an act (`rig.holding.Hands._foresees`)."""

    def __init__(self, figure: Figure, plain, start, through):
        self.figure, self.plain, self.start, self.through = figure, plain, start, through

    def then(self, s: float, lies=None) -> _Stands:
        """`_Stands` at some second of the act."""
        return self._stood([self._told([s], lies)[0]])[0]

    def soon(self, seconds, lies=None) -> None:
        """These seconds will be asked for, as far as the poses are by then as they are now: they are worked out at once, which takes little longer than one."""
        self._stood(self._told(dict.fromkeys(seconds), lies))

    def _told(self, seconds, lies) -> list:
        """What it is told at each of these seconds, by numbers alone: `(a name for all of it, the values, where in the scene it stands)`."""
        f, start, out = self.figure, self.start, []
        ways = self.through({s: Pose(says, f._controls) for s, says in ((s, {k: v for k, v in says.items() if k != ("gaze", "at")}) for s, says in self.plain.items())})
        for s in seconds:
            told = {c: v for c, v in start.items() if c[0] not in ("gaze", "holds")} | {c: float(w(np.array([s]))[0]) for c, w in ways.items() if c[0] not in ("gaze", "holds")}
            with f._as_at(s):
                values, _ = f._numbered(told, lies=lies)
                at, nth = f._stands_at(), {}
            as_ = lambda x: ("goal", x.at if isinstance(x.at, str) else nth.setdefault(x, len(nth)), x.point, x.own) if isinstance(x, Goal) else tuple(map(as_, x)) if isinstance(x, tuple) else x  # noqa: B023, E731
            out.append(((*(np.asarray(v, float).tobytes() for v in at), tuple((n, as_(w)) for n, w in values), tuple(values.values())), values, at))
        return out

    def _stood(self, told) -> list:
        """`_Stands` for each: what is said meanwhile of another second changes nothing of one that was worked out."""
        F, kept, new = self.figure.plain, self.figure._stood, {}
        for key, values, at in told:
            if key not in kept:
                new.setdefault(key[:-1], {}).setdefault(key, (values, at))
        for rows in new.values():
            rows, n = list(rows.items()), len(rows)
            F.wants.clear()
            of = rows[0][1][0] if n == 1 else {c: np.array(v, float) for c, v in zip(rows[0][1][0], zip(*(values.values() for _, (values, _) in rows)))}
            S = F.rig(F.said(of, n, looks=False), n)
            wants = dict(F.wants)  # where it wants its hands, before anything else is asked of this figure
            for k, (key, (values, at)) in enumerate(rows):
                kept[key] = _Stands((values, S if n == 1 else Row(S, k), wants if n == 1 else {hand: v[k:k + 1] for hand, v in wants.items()}))
                kept[key].at = at
        return [kept[key] for key, *_ in told]

    def hands(self, hand: str, seconds, lies=None) -> np.ndarray:
        """Where a hand is in the scene at some seconds of the act, and how it is turned as its grips are told (`M`, from its own frame). `lies` as for `then`."""
        return self._hand(hand, *self._through(seconds, lies))

    def _through(self, seconds, lies=None) -> tuple:
        """How it stands at some seconds of the act, a row each: the rig, its size and turn in the scene and its place there."""
        f, F, t = self.figure, self.figure.plain, np.asarray(seconds, float)
        ways = self.through({s: Pose({k: v for k, v in says.items() if k != ("gaze", "at")}, f._controls) for s, says in self.plain.items()})
        told = {c: np.full(t.shape, float(v)) for c, v in self.start.items() if c[0] not in ("gaze", "holds")} | {c: np.asarray(w(t), float) for c, w in ways.items() if c[0] not in ("gaze", "holds")}
        at = [f._stands_then(s) for s in t]
        A, b = (np.array([v[i] for v in at]) for i in (0, 1))
        with f._as_at(t[0]):
            values, over = f._numbered(told, lies=lies)
        if len(t) > 1:
            walks = max(np.ptp(A, 0).max(), np.ptp(b, 0).max()) > 1e-9
            for g, as_ in over.items():
                if (goes := f._goes_meanwhile(g, t, lies or {})) is not None or walks:
                    values |= {("place", (as_, i)): v for i, v in enumerate(np.linalg.solve(A, ((np.asarray(f._goal_now(g, lies or {}), float) if goes is None else goes) - b)[..., None])[..., 0].T)}
                    if ("place", (as_, 3)) in values and not f._by_own(g, True):
                        values |= {("place", (as_, 3 + i)): v for i, v in enumerate(f._turns_meanwhile(g, t, lies or {}).T)}
        return F.rig(F.said(values, len(t), looks=False), len(t)), A, b

    def _hand(self, hand: str, S, A, b) -> np.ndarray:
        F = self.figure.plain
        shape = F.hand(hand.split(" ")[0])
        bone = F.card.side(F.card.body["hand"], shape.side)
        M = np.array(S.matrix(bone))
        out = np.tile(np.eye(4), (len(A), 1, 1))
        out[:, :3, :3] = A / np.linalg.norm(A[:, :, 0], axis=1)[:, None, None] @ record._upright(M[:, :3, :3])[0] @ np.asarray(F.rig.bones[bone]["rest"], float)[:3, :3].T @ shape.frame
        out[:, :3, 3] = np.einsum("nij,nj->ni", A, M[:, :3, 3]) + b
        return out

    def arms(self, hands, seconds, lies=None) -> dict:
        """By hand, where a shoulder, an elbow, a wrist and the first joints of the fingers are in the scene at some seconds of the act, and which way of the scene the other shoulder is then."""
        F, out = self.figure.plain, {}
        S, A, b = self._through(seconds, lies)
        there = lambda p: np.einsum("nij,nj->ni", A, p) + b  # noqa: E731
        ends = {side: there(S.matrix(F.card.side(F.card.body["arm"], side))[:, :3, 3]) for side in ("left", "right")}
        for hand in hands:
            side, M = hand.split(" ")[0], self._hand(hand, S, A, b)
            tip = M[:, :3, 3] + M[:, :3, 0] * (np.linalg.norm(A[:, :, 0], axis=1) * grasp._long(F.hand(side)))[:, None]
            out[hand] = ends[side], there(F.elbows_at(S, side)), M[:, :3, 3], tip, T.unit(ends["right" if side == "left" else "left"] - ends[side])
        return out

    def at(self, hand: str, stands: _Stands) -> tuple:
        """Where a hand then is in the scene, and how it is turned."""
        bone, M = self.figure._goes_with(hand)
        A, b = stands.at
        M = (stands[1].matrix(bone) @ M)[0]
        return tuple(A @ M[:3, 3] + b), tuple(T.to_quat(A / np.linalg.norm(A[:, 0]) @ record._upright(M[None, :3, :3])[0])[0])


def _looks_ahead(told: dict) -> bool:
    """What of its look is on none of the things that it looks at some time is straight ahead. Whether it looks at any."""
    any_ = False
    for which, ahead in (("eyes", ("eyes", None)), ("head", ("head", None, 0.0)), ("body", ("body", None, 0.0))):
        shares = [v for (n, w), v in told.items() if n == "gaze" and isinstance(w, tuple) and w[0] == which and w != ahead]
        if shares or any_ and which == "body":  # a body that has never come along with a look stays where it is
            told["gaze", ahead], any_ = 1.0 - sum(shares), True
    return any_


def _own_ways(it) -> np.ndarray:
    """Three ways of the scene, in columns, along which something of it lies: its own, or the scene's for one that is slanted."""
    turn = _lies_so(it)[0]
    turn = turn / np.maximum(np.linalg.norm(turn, axis=0), 1e-12)
    return turn if np.abs(turn.T @ turn - np.eye(3)).max() < 1e-3 else np.eye(3)


def _lies_so(it) -> tuple:
    """The turn and size, and the place, of something of the scene at this line of the script."""
    from palladion.mobject.frame import Frame
    from palladion.mobject.membership import _PROBE, _affine, scene_affine

    state = _script()
    (a, off), = Frame((it if state is None else state.state(it)).node).map_groups([(_PROBE.copy(), NONE3)])
    A, b = (now(v, "how a thing lies") for v in _affine(a, off))  # one that goes by a value, as that is here
    if (above := scene_affine(it)) is not None:
        M, t = (now(v, "how a thing lies") for v in above)
        A, b = M @ A, M @ b + t
    return A, b


def goal_now(goal: Goal):
    """Where a goal in the scene is at this line of the script."""
    if isinstance(goal.at, Follows):
        return goal.at.now()
    return now(goal.at(X.time()), "a place") if callable(goal.at) else goal.at


def _thrown(late: list, begun, places: list, beat: float, damping_ratio: float, cut: float, dt: float, trails: bool = True) -> list:
    """The steps of one updater that have a point, a tracker for each axis, come after `places` on a spring (`rig.spring.following`). What is put elsewhere
    in an instant, its speed changed by more than `cut`, takes along what hangs from it as that hangs then: a pose from which an act begins throws
    nothing. `trails`: it stays behind what goes on evenly; without, it is behind only as that goes faster or slower. `begun` is 0 in the film's first frame, which is before any of them."""
    (a, b), (c, d) = (tuple(map(float, row)) for row in over(dt, beat, damping_ratio))
    last = [Tracker() for _ in places]
    for n, to in zip(last, places):
        n.value = (to, 0.0)
    moves = [(to - n.read("value", 0)) / dt for n, to in zip(last, places)]
    jumps = (_length([v - n.read("value", 1) for n, v in zip(last, moves)]) > cut) | (begun.read("value", 0) < .5)
    out = [(begun, lambda s: (1.0, 0.0))]
    for n, was, to, move in zip(late, last, places, moves):
        going = X.where(jumps, was.read("value", 1), move)
        lag = going * (behind(beat, damping_ratio) if trails else 0.0)

        def step(s, was=was, to=to, going=going, lag=lag):
            off, speed = s.value[0] - was.read("value", 0) + lag, s.value[1] - going
            off, speed = a * off + b * speed - lag, c * off + d * speed + going
            rest = (abs(off) < SETTLED) & (abs(speed) < SETTLED)
            return X.where(rest, to, to + off), X.where(rest, 0.0, speed)

        out += [(n, step), (was, lambda s, to=to, going=going: (to, going))]
    return out


def _length(v):
    return X.sqrt(sum(x * x for x in v) + 1e-18)


def _moves(value: ValueTracker) -> bool:
    return "_moves" in value.__dict__ or isinstance(fold(value.node.base("value")[0]), X.Expr)


def _has_skin(node) -> bool:
    return isinstance(node, Surface) or any(map(_has_skin, node.children))


def _goals(controls) -> list:
    """The things that controls are about being on, or looking at."""
    return [w[1] for _, w in controls if isinstance(w, tuple) and w[0] in ("on", "by", "half", "held", "eyes", "head", "body", "against") and isinstance(w[1], Goal)]


def _along(ways, half) -> list:
    """Half the size of a thing along other ways, each given in those that `half` is told in, as a ball pressed into its box has it."""
    return [np.sqrt(sum((a * h) * (a * h) for a, h in zip(way, half)) + 1e-18) / np.sqrt(sum(a * a for a in way)) ** 2 for way in ways]


def _with(control, over):
    """A control with other goals in place of its own."""
    name, w = control
    return (name, tuple(over.get(x, x) if isinstance(x, Goal) else x for x in w)) if isinstance(w, tuple) else control


def _called(control, names) -> str:
    """A control's name in a program, the same in every run."""
    name, w = control
    say = lambda x: names.get(id(x.at), repr(x.at)) if isinstance(x, Goal) else say_all(x) if isinstance(x, tuple) else str(x)  # noqa: E731
    say_all = lambda xs: " ".join(map(say, xs))  # noqa: E731
    return f"{name}: {say_all(w) if isinstance(w, tuple) else w}"


@functools.lru_cache(None)
def _table(seed: int) -> X.SampledTable:
    """A minute of the lids by themselves, and of the small jumps of the eyes."""
    long, rate = 61.0, 60
    t = np.arange(int(long * rate) + 1) / rate
    down = np.zeros(len(t))
    for at in looks.blinks(seed, long - 1):
        down = np.maximum(down, looks.blink(t, at))
    x, y = darting([d for d in darts(seed, long) if d[0] < long - .5] + [(long - .2, 0.0, 0.0)], t)
    return X.SampledTable(0.0, long, np.stack([down, x, y], 1))


def _unrest(seed: int) -> list:
    """The lids, and how far aside and up the eyes are, as they go by themselves."""
    return [X.sampled(_table(seed), X.mod(X.time(), 61.0), i) for i in range(3)]


def _look(file, node, name, slot, clear=False, inside=()):
    """As its file has it: a picture or a colour, how rough it is and how far a metal."""
    look = file.looks.get(name, {})
    of = list(look.get("materials", {}).values()) or [{}]
    k = of[slot] if slot < len(of) and isinstance(of[slot], dict) else {}
    own, tint = look.get("picture", f"{name}/color"), look.get("tint", (1, 1, 1, 1))
    if clear:  # what a clear thing mirrors is a twenty-fifth of what a white metal does, and the rest is what lies behind it
        surface_look(node, "Figure", material=None, color=(1.0, 1.0, 1.0), default=(1, 1, 1), metalness=1.0, roughness=CORNEA)
        node.opacity, node.double_sided = .04, False
        return
    node.double_sided = bool(look.get("both", True))  # as Blender draws what says nothing else: one sees into an eye by its pupil
    pictures = {k: named for k in ("rough", "metal", "normal") if (named := look.get(k, f"{name}/{k}")) in file.pictures}
    rough = _rough(file, pictures["rough"]) if "rough" in pictures else min(max(float(k.get("rough", .5)), .05), 1.0)
    if name in inside:  # a lamp's glint on one tooth of a row in the dark would be one too
        rough = max(rough, .6) if isinstance(rough, float) else .6
    encoded = lambda c: tuple(float(v) for v in np.where(np.asarray(c, float) <= .0031308, 12.92 * np.asarray(c, float), 1.055 * np.maximum(np.asarray(c, float), 0) ** (1 / 2.4) - .055))  # noqa: E731
    color = _picture(file, own, look.get("alpha") is not None, (name, inside) if name in inside else None) if own in file.pictures else encoded(k.get("color", tint[:3]))
    surface_look(node, "Figure", material=None, color=color, default=(.6, .6, .6), metalness=_picture(file, pictures["metal"], False) if "metal" in pictures else float(k.get("metal", 0.0)), roughness=rough,
                 normal=_picture(file, pictures["normal"], False) if "normal" in pictures else None)
    if "glows" in look:
        node.emission, node.casts_shadows = tuple(look["glows"]), False  # a lamp set in it is not shut in
    if look.get("alpha") == "mix" and own in file.pictures:  # `engine.shapes` doesn't draw such a picture under lamps yet: what shines on an eye, a veil
        node.visible = False
    if own not in file.pictures and tint[3] < 1:
        node.opacity = float(tint[3])


def _under_clear(file, clear, meshes) -> set:
    """The meshes that lie right behind a clear one, an eye behind its front: what a lamp mirrors it does there, and the gloss of what is behind would lie over iris and pupil as a second, pale one."""
    def box(n):
        m = file.skins.meshes[n]
        p = np.asarray(m.points, float) if m.own is None else record._moved(m.own[0], np.asarray(m.points, float))  # all in the figure's own space
        return p.min(0), p.max(0)

    out = set()
    for low, high in (box(n) for n in clear if n in meshes):
        for n in meshes:
            a, b = box(n)
            if n not in clear and (a <= (low + high) / 2 + .5 * (high - low).max()).all() and (b >= (low + high) / 2 - .5 * (high - low).max()).all() and (b - a).max() < 2.5 * (high - low).max():
                out.add(n)
    return out


@functools.lru_cache(None)
def _rough(file, name):
    """A picture of how rough a mesh is, or the number where that is one. Where no face lies it is 0, and what is mixed with that along the faces'
    borders would shine as a line: there it has what lies next to it inside."""
    a = file.pictures[name].astype(np.float32)
    near = lambda x: [np.roll(x, by, axis) for by, axis in ((1, 0), (-1, 0), (1, 1), (-1, 1))]  # noqa: E731
    known = a > 0
    known = np.logical_and.reduce([known, *near(known)]) if not known.all() else known
    if not known.any():
        return .5
    low, high = np.percentile(a[known], (1, 99))
    if high - low < 3:
        return min(max(float(np.median(a[known])) / 255, .05), 1.0)
    a = np.where(known, a, 0)
    for _ in range(12):
        if known.all():
            break
        n = sum(x.astype(np.float32) for x in near(known))
        a = np.where(known, a, sum(near(a)) / np.maximum(n, 1))
        known = known | (n > 0)
    a = np.where(known, a, np.median(a[known]))
    return ImagePaint(np.dstack([np.repeat((a[::-1, :, None] + .5).astype(np.uint8), 3, 2), np.full(a.shape, 255, np.uint8)]))


def _shut_in(file, mesh, all_, high: int, wide: int):
    """How much of the light there is reaches each place of the picture on a mesh that lies inside a mouth: teeth and a tongue get darker to the back, as
    the lips and cheeks about them have it, which no lamp of a scene knows."""
    front = min(float(file.skins.meshes[n].points[:, 1].min()) for n in all_)
    tops = {n: float(file.skins.meshes[n].points[:, 2].max()) for n in all_}
    under = .3 if tops[mesh] < max(tops.values()) - .01 else 1.0  # upper lip and teeth stand before the light for what is below them: one bright lower tooth is a fang
    m, look, n = file.skins.meshes[mesh], file.looks.get(mesh, {}), 256
    uv = (m.uv - np.asarray(look.get("low", (0, 0)))) / np.asarray(look.get("tiles", (1, 1)))
    start = np.cumsum(m.face_sizes) - m.face_sizes
    total, count = np.zeros((n, n)), np.zeros((n, n))
    grid = np.array([(i, j) for i in range(13) for j in range(13 - i)]) / 12
    for i in range(1, int(m.face_sizes.max()) - 1):
        f = start[m.face_sizes > i + 1]
        three = np.stack([f, f + i, f + i + 1], 1)
        w = np.stack([1 - grid.sum(1), *grid.T], 1)
        at = np.clip((np.einsum("gk,fkc->fgc", w, uv[three]) * n).astype(int), 0, n - 1).reshape(-1, 2)
        back = np.einsum("gk,fk->fg", w, m.points[m.corners[three], 1] - front).reshape(-1)
        np.add.at(total, (at[:, 1], at[:, 0]), under * (.06 + .94 * np.exp(-(back / .032) ** 2)))
        np.add.at(count, (at[:, 1], at[:, 0]), 1)
    for _ in range(24):  # what lies beside the faces is what they are at their edges
        near = lambda x: sum(np.roll(x, by, axis) for by, axis in ((1, 0), (-1, 0), (1, 1), (-1, 1)))  # noqa: E731
        t, c = near(np.where(count > 0, total / np.maximum(count, 1), 0)), near((count > 0) * 1.0)
        total, count = np.where(count > 0, total, t), np.where(count > 0, count, c)
    lit = np.where(count > 0, total / np.maximum(count, 1), under)
    y, x = (np.clip((np.arange(k) + .5) / k * n - .5, 0, n - 1) for k in (high, wide))
    j, i = np.minimum(y.astype(int), n - 2), np.minimum(x.astype(int), n - 2)
    v, u = (y - j)[:, None], (x - i)[None]
    return (lit[j][:, i] * (1 - u) + lit[j][:, i + 1] * u) * (1 - v) + (lit[j + 1][:, i] * (1 - u) + lit[j + 1][:, i + 1] * u) * v


@functools.lru_cache(None)
def _picture(file, name, through, inside=None):
    """A picture of the file, whose first row is its lowest, as an image paint has it; its alpha where that is said to let light `through`. `inside`: the
    mesh and all that lie in the mouth with it, if it does."""
    a = file.pictures[name]
    if inside is not None:
        a = np.concatenate([np.clip(a[..., :3] * _shut_in(file, *inside, *a.shape[:2])[..., None] ** (1 / 2.2) + .5, 0, 255).astype(np.uint8), a[..., 3:]], 2)
    a = a[::-1]
    if a.ndim == 2:
        a = np.repeat(a[..., None], 3, 2)
    return ImagePaint(np.ascontiguousarray(a) if through and a.shape[2] == 4 else np.concatenate([a[..., :3], np.full((*a.shape[:2], 1), 255, np.uint8)], 2))


__all__ = ["Figure", "Part"]
