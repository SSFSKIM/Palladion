"""A solid figure in a scene: `Figure`, whose controls are values that acts and lines move, its rig, told what they are at each moment, and the
meshes that the rig bends (`record.py`)."""

from __future__ import annotations

import copy
import functools
import hashlib
import os
import pickle
import weakref
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import Group, rigs
from palladion.core.nodes import P, ReadTarget
from palladion.expr import read
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.rig import looks
from palladion.rig.pose import Pose
from palladion.rig.posed import Posable
from palladion.rig.reads import NONE3, _script, now
from palladion.three_d.coloring import SpaceHandle, surface_look
from palladion.three_d.images import ImagePaint

from . import record
from .figure import OVERLAP, WITHIN, Gazes, breathes, darting, darts, sways, went
from .figure import Figure as Plain
from .words import Follows, Goal


def _kept(what: str, by: tuple, make):
    """What `make()` gives, kept between runs under all that it comes from: `by`, and this package's own text."""
    from palladion.results import _store

    store = _store(_kept)
    if store is None:
        return make()
    path = store.root / "figures" / f"{what}-{hashlib.sha256(repr((_text(), by)).encode()).hexdigest()[:40]}.pickle"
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
def _text() -> str:
    """The text that this package, the words' tables and the schema are."""
    here = Path(__file__).parent
    files = [*sorted(here.glob("*.py")), here.parent / "rig" / "face.py", *sorted((here.parent / "ir").glob("schema_fb*"))]
    return hashlib.sha256(b"".join(f.read_bytes() for f in files if f.is_file())).hexdigest()


@functools.lru_cache(None)
def _file(file) -> tuple:
    """What a figure's file is, without reading it whole."""
    return tuple((f.name, f.stat().st_size, f.stat().st_mtime_ns) for f in sorted({*file.folder.iterdir(), Path(file.card)}) if f.is_file())


@functools.lru_cache(None)
def _skins(file, name, levels):
    """A mesh's skin and its faces, as bytes that every figure of this file shares."""
    def make():
        look = file.looks.get(name, {})
        k = record.skin(file.skins, name, levels, look.get("low", (0, 0)), look.get("tiles", (1, 1)))
        sizes, corners, _ = file.skins.cage(name)
        start = np.cumsum(sizes) - sizes
        fan = np.concatenate([np.stack([start[sizes > i + 1], start[sizes > i + 1] + i, start[sizes > i + 1] + i + 1], 1) for i in range(1, int(sizes.max()) - 1)])
        rest = file.skins.points(name, file.rig({}, 1), "cage")[0]
        m = file.skins.meshes[name]
        if m.own:
            rest = record._moved(m.own[0], rest)
        slots = [int(s) for s in np.unique(m.slot)]
        return record.skin_bytes(k), [record.mesh_bytes(q) for q in k.mesh] if k.mesh else None, (rest.reshape(-1), corners[fan].reshape(-1).astype(np.uint32), np.zeros(0)), slots

    return _kept("skin", (_file(file), name, levels), make)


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
        self.values = self(self.times)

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


class Figure(Posable, SpaceHandle):
    """A solid figure that acts: `girl = P.Figure("rain")`, by its file's name or folder. Poses speak of it in the drawn figures' words, and it goes
    through them by `P.Act`:

        self.play(P.Act(girl, {0: {"gaze": cup}, 1.6: {"brows": {"sad": .6}}, (2.5, 3.4): {"right hand": {"at": cup, "with": "fingers"}, "mouth": {"smile": .8}}}))

    A pose's moment is when it has arrived; until it has to set out a thing stands still. Hands, feet and looks go to a point, to a thing of the
    scene, which they stay on wherever that goes, or to a place of the figure's own ("chin"). `blinks=(2.5, 6.4)`: when it blinks beside those of its own.

    `alive`: breath, blinks and the small unrest of eyes and head, a value of its own: `girl.alive.animate.set_value(0)` for a statue. `girl["head"]`
    goes with a part of it, and so does what is added to that: `girl["right hand"].add(cup)`. `levels`: how often its faces are divided, else as its
    maker has it. `girl.sheet(path=...)` draws every word it knows, `girl.act(poses).strip(path=...)` an act before it is played."""

    _ACTS = {"overlap": OVERLAP, "push": 0.0, "within": WITHIN, "blinks": ()}
    _KEPT = (*Posable._KEPT, "alive", "_parts")

    def __init__(self, name: str, *, alive: float = 1.0, levels: int | None = None, key: str | None = None):
        F = self.plain = name if isinstance(name, Plain) else Plain(name)
        self._speaks(F._controls)
        self._parts: dict[str, Part] = {}
        self.rig = rigs.Rig(b"", {}, (), key="rig")
        node = Group(self.rig, key=key, type_name="Figure")
        self.meshes = [n for n in F.file.skins.meshes if n not in F.card.hidden]
        self._drawn = []
        for part, mesh in enumerate(self.meshes):
            skin, own, rest, slots = _skins(F.file, mesh, levels)
            for i, slot in enumerate(slots):
                s = rigs.BentSurface(rigs.Bent(self.rig, part, skin, own[i] if own else None, 0 if own else i), mesh=rest, uvs=np.zeros(2 * len(rest[0]) // 3), key=f"{mesh}/{slot}" if len(slots) > 1 else mesh, type_name="Mesh")
                _look(F.file, s, mesh, slot)
                self._drawn.append(s)
                node.add(s)
        super().__init__(node)
        self.rig._figure = weakref.ref(self)
        self.alive = self._own(ValueTracker(float(alive)))

    def __repr__(self) -> str:
        return f"<P.Figure {self.plain.name!r}>"

    # -- pictures while a script is written ----------------------------------------------
    def sheet(self, *args, **how):
        """A page of its face in each word it knows (`figures.Figure.sheet`)."""
        return self.plain.sheet(*args, **how)

    def act(self, poses, **how):
        """The act by itself, for pictures of it: `girl.act(poses).strip(4, 7, .125, path="strip.png")`. `P.Act(girl, poses)` plays it. What poses name
        of the scene is where it is at this line of the script."""
        here = copy.copy(self.plain)
        here._standing(*self._stands_at())
        return here.act(poses, **how)

    def words(self) -> str:
        """What poses may say of it: `print(girl.words())`."""
        return self.plain.words()

    # -- where it is -----------------------------------------------------------------------
    def _points(self):
        return np.concatenate([s.mesh[0].reshape(-1, 3) for s in self._drawn])

    def _placed_members(self) -> list:
        return [*super()._placed_members(), *self.__dict__.get("_parts", {}).values()]

    def _copied(self) -> None:
        super()._copied()
        self.rig._figure = weakref.ref(self)
        for p in self._parts.values():
            p._parents[id(self)] = weakref.ref(self)
        self._unsettled = True

    def __getitem__(self, name) -> Part:
        """What goes with a part of it: a place of its own, a word of its body ("head", "right hand"), or a bone by its rig's name. What is added to
        it lies there in the figure's own directions as it stands: x to its left, -y forward, z up."""
        if not isinstance(name, str):
            return super().__getitem__(name)
        return self._itself._part(name)

    def _part(self, name: str, still: bool = False) -> Part:
        """`still`: where the part is but for the turn of the head after what is looked at, for two who look at each other."""
        it, called = self, name + ", still" * still
        got = it._parts.get(called)
        if got is None:
            it._goes_with(name)
            at = it._reads(len(it._parts))
            node = Group(key="at " + called)
            node.translation, node.rotation, node.scale = tuple(at[:3]), (at[4], at[5], at[6], at[3]), tuple(at[7:10])
            it.node.add(node)
            got = it._parts[called] = Part(node, name)
            got._parents[id(it)] = weakref.ref(it)
            it._unsettled = True
        return got

    def _reads(self, part: int) -> list:
        """What the rig says of a part, by its number: its place, turn (w first), size and how far it leans (`record.Recording`)."""
        return [read(ReadTarget(self.rig, "rig_number", P.Translation, 13 * part + i, False)) for i in range(13)]

    def _goes_with(self, name: str) -> tuple:
        """The bone that a part's name means, and from it to a frame that stands there as the figure does at rest."""
        F = self.plain
        c, B = F.card, F.rig.bones
        side, _, what = name.rpartition(" ")
        if name in c.places:
            bone, *p = c.places[name]
        elif name in B:
            bone, p = name, B[name]["rest"][:3, 3]
        else:
            bone = c.body.get(what if side in ("left", "right") else name)
            bone = bone[-1][0] if isinstance(bone, list) else bone and c.side(bone, side or "left")
            if bone is None:
                from palladion.rig.skeleton import _near

                raise KeyError(f"{name!r} is no part of {self!r}: {_near(name, (*c.places, *(k for k in c.body), *B))}")
            p = B[bone]["rest"][:3, 3]
        M = np.eye(4)
        M[:3, 3] = p
        return bone, (np.linalg.inv(B[bone]["rest"]) @ M)[None]

    # -- what poses say of it ----------------------------------------------------------------
    @property
    def rest(self) -> Pose:
        """As it stands before anything is said of it."""
        return Pose({**self._controls.rest, **self.plain.stands}, self._controls, self._itself)

    def _at_rest(self, control) -> float:
        return self.plain.stands.get(control, self._controls.value_at_rest(control))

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
        """With what follows for goals it doesn't name: a hand is on one thing, and so are the eyes."""
        says, said = dict(pose._says), self._all_said()
        look = says.pop(("gaze", "at"), None)
        keys = {0.0: Pose(says, self._controls)}
        self.plain.on_goals(keys, Pose({**self.plain.stands, **dict.fromkeys(said, 0.0)}, self._controls))
        says = dict(keys[0.0]._says)
        if look is not None:
            goal, share, _ = look
            says |= {c: 0.0 for c in said if c[0] == "gaze" and isinstance(c[1], tuple)}
            if goal is not None:
                says |= {("gaze", ("eyes", goal)): 1.0, ("gaze", ("head", goal, share)): 1.0}
        return Pose(says, self._controls, self._itself)

    # -- an act of it ------------------------------------------------------------------------
    def _starts(self, poses) -> Pose:
        return self._pose_of(dict.fromkeys([*self.plain.stands, *(c for p in poses for c in p if c != ("gaze", "at")), *self._all_said()]))

    def _elsewhere(self, start: Pose, poses) -> Pose | None:
        now_ = self._starts(poses)
        return now_ if any(abs(v - start.get(c, self._at_rest(c))) > 1e-9 for c, v in now_.items()) else None

    def _ways_through(self, keys, start: Pose, *, blinks=(), begins=None, within=None, overlap=None, push=0.0, **_round) -> dict:
        F, c, plain, seen = self.plain, self._controls, {}, []
        for t, p in keys.items():
            says = dict(p._says)
            if ("gaze", "at") in says:
                seen.append((float(t), says.pop(("gaze", "at"))))
            plain[t] = Pose(says, c)
        ways = F.ways(plain, start, within=within, overlap=overlap, push=push, begins=begins)
        if not seen and not blinks:
            return ways
        now_at = {w: v for w, v in start.items() if w[0] == "gaze" and isinstance(w[1], tuple) and v > .5}
        first = next((w[1][1] for w in now_at if w[1][0] == "eyes"), None)
        share = next((w[1][2] for w in now_at if w[1][0] == "head" and w[1][1] == first), 0.0)
        seen.sort(key=lambda g: g[0])
        gazes = Gazes(seen if seen and seen[0][0] <= 0 else [(0.0, (first, share, True)), *seen])
        t = np.array([max(s, 0.0) for s, _ in gazes.looks])
        values = {w: np.broadcast_to(v, t.shape) for w, v in start.items() if w[0] != "gaze"} | {w: way(t) for w, way in ways.items()}
        values, over = self._numbered(values, [g for _, (g, _, _) in gazes.looks])
        Gazes.measured(swap := Gazes([(s, (over.get(g, g), h, b)) for s, (g, h, b) in gazes.looks]), F, values)
        gazes.timed = swap.timed
        shown = [w for w in gazes.values(t) if w != _LIDS and w[1][1] is not None] if seen else []
        old = [w for w in start if seen and w[0] == "gaze" and isinstance(w[1], tuple) and start[w] > 1e-9 and w not in shown]
        return ways | {w: _Looking(gazes, w, blinks, start.get(w, 0.0)) for w in (*shown, *old, _LIDS)}

    def _value_of(self, way, t):
        return way(t) if isinstance(way, _Looking) else went(way, t)

    def _numbered(self, values: dict, more=()) -> tuple:
        """Values with the goals that lie in the scene, those of `more` too, at the places where they are at this line of the script, for the plain
        form; and what stands for each."""
        goals = [g for g in dict.fromkeys([*more, *_goals(values)]) if g is not None and not isinstance(g.at, str)]
        over = {g: Goal(_Numbered()) for g in goals}
        values = {_with(w, over): v for w, v in values.items()}
        if goals:
            A, b = self._stands_at()
            values |= {("place", (over[g], i)): x for g in goals for i, x in enumerate(np.linalg.solve(A, np.asarray(goal_now(g), float) - b))}
        return values, over

    def _stands_at(self) -> tuple:
        """Its size and turn, and its place in the scene, at this line of the script."""
        from palladion.mobject.frame import Frame
        from palladion.mobject.membership import _PROBE, _affine, scene_affine

        state = _script()
        (a, off), = Frame((self if state is None else state.state(self)).node).map_groups([(_PROBE.copy(), NONE3)])
        A, b = (np.asarray(v, float) for v in _affine(a, off))
        if (above := scene_affine(self)) is not None:
            M, t = (np.asarray(v, float) for v in above)
            A, b = M @ A, M @ b + t
        return A, b

    def _part_now(self, name: str) -> np.ndarray:
        """Where a part of it is at this line of the script, unrest and breath apart."""
        A, b = self._stands_at()
        return A @ self._bone_now(name)[0, :3, 3] + b

    def _bone_now(self, name: str) -> np.ndarray:
        values, _ = self._numbered(dict(self._starts([])))
        bone, M = self._goes_with(name)
        return self.plain.rig(self.plain.said(values, 1), 1).matrix(bone) @ M

    def _numbers_now(self, part: int) -> np.ndarray:
        """What its rig says of a part at this line of the script, as `_reads` has it (`rig.reads` asks)."""
        return record.of_part(self._bone_now([p.name for p in self._parts.values()][part]))[0]

    def _looks_back(self, at) -> bool:
        """Whether what a goal is on goes, through what others look at or reach for, by where this figure's head is turned."""
        seen, stack = set(), [at]
        while stack:
            of = stack.pop()
            if isinstance(of, Follows) and isinstance(of.of, Part) and id(f := of.of.figure) not in seen:
                seen.add(id(f))
                stack += [g.at for g in _goals(f._said)]
        return id(self) in seen

    def _place(self, goal: Goal, t) -> tuple:
        """A goal in the figure's own coordinates at every moment."""
        at = goal.at
        p = at.of.figure._part(at.of.name, True)._stays() if isinstance(at, Follows) and isinstance(at.of, Part) and self._looks_back(at) else at(t) if callable(at) else at
        m = [self._itself.node.read_world(i) for i in (0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14)]
        x, y, z, at = m[:3], m[3:6], m[6:9], m[9:]
        cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])  # noqa: E731
        dot = lambda a, b: a[0] * b[0] + a[1] * b[1] + a[2] * b[2]  # noqa: E731
        d, rows = [a - b for a, b in zip(p, at)], (cross(y, z), cross(z, x), cross(x, y))
        size = dot(x, rows[0])
        return tuple(dot(r, d) / size for r in rows)

    # -- what the engine is told -------------------------------------------------------------
    def _write_out(self) -> None:
        """Its program is made for the controls that something is said of, and each is told its value."""
        F, said, t = self.plain, self._said, X.time()
        told = {c: v.node.read("value", 0) for c, v in said.items()}
        told |= {c: v for c, v in F.stands.items() if c not in told}
        for n, shapes in self._controls.drawings.items():
            others = [told[n, ("drawing", d)] for d in shapes[1:] if (n, ("drawing", d)) in told]
            if others:
                told[n, ("drawing", shapes[0])] = 1.0 - sum(others)
        for which, ahead in (("eyes", ("eyes", None)), ("head", ("head", None, 0.0))):
            shares = [v for (n, w), v in told.items() if n == "gaze" and isinstance(w, tuple) and w[0] == which]
            if shares:
                told["gaze", ahead] = 1.0 - sum(shares)
                told.setdefault(_LIDS, 0.0)
        goals = {g: self._place(g, t) for g in dict.fromkeys(_goals(told)) if not isinstance(g.at, str)}
        alive = self.alive.node.read("value", 0)
        if _moves(self.alive) or fold(self.alive.node.base("value")[0]) != 0:
            b, w = ("face", ("number", "blink")), ("face", ("number", "breath"))
            own = _unrest(F.seed)
            told[b] = np.maximum(told.get(b, 0.0), own[0] * np.minimum(20 * alive, 1.0))
            told[w] = told.get(w, 0.0) + alive * breathes(t, F.seed)
            told |= {("gaze", ("sway", k)): alive * v for k, v in enumerate(sways(t, F.seed))} | {("gaze", ("dart", k)): alive * v for k, v in enumerate(own[1:])}
        # The program knows a goal by its number, so that one made for a scene serves wherever its goals are.
        over = {g: Goal(_Numbered()) for g in goals}
        names = {id(o.at): f"goal {i}" for i, o in enumerate(over.values())}
        inputs = {_with(c, over): X.lift(v) for c, v in told.items()} | {("place", (over[g], i)): X.lift(v) for g, p in goals.items() for i, v in enumerate(p)}
        called = {c: _called(c, names) for c in inputs}
        order = sorted(inputs, key=called.get)
        parts = {n: (*self._goes_with(p.name), n != p.name) for n, p in self._parts.items()}

        def make():
            at_rest = {c: self._at_rest(c) if c[0] != "place" else 0.0 for c in order}
            R = record.Recording(F, {called[c]: at_rest[c] for c in order}, lambda k: F.rig(F.said({c: k[called[c]] for c in order}, 1), 1), self.meshes, parts, lambda k: F.rig(F.said({c: k[called[c]] for c in order}, 1, looks=False), 1))
            fields, readings = R.fields()
            return record.program_bytes(fields), fields["inputs"], readings, R.leans

        program, asks, readings, leans = _kept("program", (_file(F.file), [called[c] for c in order], self.meshes, [(n, b, M.tolist(), still) for n, (b, M, still) in parts.items()]), make)
        for i, (n, part) in enumerate(self._parts.items()):
            if n in leans:
                part.node.skew = tuple(self._reads(i)[10:])
        by = {repr(called[c]): v for c, v in inputs.items()}
        self.rig.program = program
        self.rig.values = {i: by[n] for i, n in enumerate(asks)}
        self.rig.readings = tuple((n, count, tuple(sorted(waits))) for n, count, waits in readings)


class Part(Owner):
    """What goes with a part of a figure; what is added to it lies there and goes with it."""

    def __init__(self, node, name: str):
        self.name = name
        super().__init__(node)

    @property
    def figure(self) -> Figure:
        return next(f for p in self._parents.values() if isinstance(f := p(), Figure))

    def __repr__(self) -> str:
        return f"<{self.figure!r}[{self.name!r}]>"

    def get_center(self):
        """Where it is at this line of the script."""
        return self.figure._itself._part_now(self.name)

    def _stays(self) -> tuple:
        """And at every moment, for who goes on being on it (`words.Follows`)."""
        return tuple(self.node.read_world(i) for i in (12, 13, 14))


def goal_now(goal: Goal):
    """Where a goal in the scene is at this line of the script."""
    if isinstance(goal.at, Follows):
        return goal.at.now()
    return now(goal.at(X.time()), "a place") if callable(goal.at) else goal.at


def _moves(value: ValueTracker) -> bool:
    return "_moves" in value.__dict__ or isinstance(fold(value.node.base("value")[0]), X.Expr)


def _goals(controls) -> list:
    """The things that controls are about being on, or looking at."""
    return [w[1] for _, w in controls if isinstance(w, tuple) and w[0] in ("on", "by", "eyes", "head") and isinstance(w[1], Goal)]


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


def _look(file, node, name, slot):
    """As its file has it: a picture or a colour, how rough it is and how far a metal."""
    look = file.looks.get(name, {})
    of = list(look.get("materials", {}).values()) or [{}]
    k = of[slot] if slot < len(of) and isinstance(of[slot], dict) else {}
    own, tint = look.get("picture", f"{name}/color"), look.get("tint", (1, 1, 1, 1))
    node.double_sided = bool(look.get("both", False))
    rough = _picture(file, f"{name}/rough", False) if f"{name}/rough" in file.pictures else min(max(float(k.get("rough", .5)), .05), 1.0)
    encoded = lambda c: tuple(float(v) for v in np.where(np.asarray(c, float) <= .0031308, 12.92 * np.asarray(c, float), 1.055 * np.maximum(np.asarray(c, float), 0) ** (1 / 2.4) - .055))  # noqa: E731
    color = _picture(file, own, look.get("alpha") is not None) if own in file.pictures else encoded(k.get("color", tint[:3]))
    surface_look(node, "Figure", material=None, color=color, default=(.6, .6, .6), metalness=float(k.get("metal", 0.0)), roughness=rough)
    if look.get("alpha") == "mix" and own in file.pictures:  # `engine.shapes` doesn't draw such a picture under lamps yet: what shines on an eye, a veil
        node.visible = False
    if "cornea" in name:
        node.opacity = .12
    elif own not in file.pictures and tint[3] < 1:
        node.opacity = float(tint[3])


@functools.lru_cache(None)
def _picture(file, name, through):
    """A picture of the file, whose first row is its lowest, as an image paint has it; its alpha where that is said to let light `through`."""
    a = file.pictures[name][::-1]
    if a.ndim == 2:
        a = np.repeat(a[..., None], 3, 2)
    return ImagePaint(np.ascontiguousarray(a) if through and a.shape[2] == 4 else np.concatenate([a[..., :3], np.full((*a.shape[:2], 1), 255, np.uint8)], 2))


__all__ = ["Figure", "Part"]
