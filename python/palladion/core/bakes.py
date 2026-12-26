"""Simulations (package.fbs Bake, Wind, Pin): what is worked out once, moment after moment, and then drawn as an author's own
samples are. Here a scene's cloths and smokes become what a package says of them (`settle`); the engine works them out."""

from __future__ import annotations

import math
from dataclasses import dataclass, field, replace

import numpy as np

from palladion.ir import schema_fb as fb

from .nodes import Density, Node, Prop, Surface, Tracker
from .timing import FLICKS_PER_SECOND

P = fb.PropertyId
GRAVITY = (0.0, 0.0, -9.81)
made = False  # whether this process has made anything that a simulation moves: until then a scene has none to look for


class Wind(Tracker):
    """Air that moves over the whole scene. `only`, `exclude`: the surfaces it blows on, or doesn't."""

    KIND = fb.NodeKind.Wind
    NAMES = ("only", "exclude")
    velocity = Prop(P.Velocity, 3)
    gusts = Prop(P.Gusts, 1)

    def __init__(self, *, lumps: float = 1.5, only=None, exclude=None, **kw):
        super().__init__(**kw)
        self.lumps = float(lumps)
        self.only, self.exclude = (None if v is None else tuple(v) for v in (only, exclude))


class Pin(Tracker):
    """What holds points of a cloth: `points` as its author counts them, `held_to` the node that they go along with, none: the
    cloth's own space."""

    KIND = fb.NodeKind.Pin
    NAMES = ("held_to",)
    strength = Prop(P.Strength, 1)
    slack = Prop(P.Slack, 1)

    def __init__(self, points: np.ndarray, held_to: Node | None = None, *, on: On | None = None, **kw):
        super().__init__(**kw)
        self.points, self.held_to, self.on = points, held_to, on


@dataclass(eq=False)
class On:
    """Where the points of a pin lie on the surface that holds them, which may bend: each has a share of three of its points."""

    among: np.ndarray  # n x 3, points as that surface's mesh counts them
    shares: np.ndarray  # n x 3
    far: np.ndarray | None = None  # of each, how many metres it may be from there before it is held


@dataclass(frozen=True)
class Fabric:
    """package.fbs Fabric."""

    weight: float
    stretch: tuple[float, float]
    shear: float
    bend: tuple[float, float]
    friction: float = 0.35
    loss: float = 0.003


@dataclass(eq=False)
class Over:
    """What is drawn of a cloth where that is a finer mesh than the one that is worked out, or one with a thickness: each of its points lies among three of
    the cloth's, by the shares of the second and the third, and stands so high over them (package.fbs ClothPart)."""

    among: np.ndarray  # n x 3, the drawn mesh's points in its author's order
    shares: np.ndarray  # n x 3
    order: object  # the cloth's own points and triangles as they are kept (shapes.Constant)


@dataclass(eq=False)
class Cloth:
    """What is said of a surface that is cloth: `Surface.cloth`. Its points are `Surface.shape`'s, at the start."""

    pattern: np.ndarray  # n x 2, or faces x 3 x 2 where a seam's two sides lie apart, or where each triangle is laid flat by itself (`apart`)
    start: np.ndarray  # n x 3
    fabric: Fabric
    inertia: float = 1.0  # how much of the way and the turning of what it lies in it feels
    settle: float | None = None  # seconds before the scene begins; None: some, where a wind blows on it
    layers: np.ndarray | None = None  # faces x 2, in the author's order
    pins: list[Pin] = field(default_factory=list)
    draft: bool = False  # its points lie further apart than its fabric asks, for a quick look
    touches: tuple[Node, ...] = ()  # what it can't go through: every surface of each
    over: Over | None = None
    met: tuple[Node, ...] = ()  # and what whoever wears it is told to sit on
    faces: np.ndarray | None = None  # n x 3, of the author's points
    area: float = 0.0  # m2
    apart: bool = False  # no flat piece makes it: `pattern` has each triangle by itself
    from_rest: bool = False  # the figures that it hangs from and touches come from their rest while it settles


class Vent(Tracker):
    """Where smoke comes out: a child of the smoke's Density. Its form is a "ball" of the radius `size[0]`, a "disc" of that radius and twice
    `size[1]` high along z, or a "box" of twice `size`; or the skins of all that `of` holds."""

    KIND = fb.NodeKind.Vent
    NAMES = ("of",)
    FORMS = {"ball": fb.VentForm.Ball, "disc": fb.VentForm.Disc, "box": fb.VentForm.Box}
    velocity, outward = Prop(P.Velocity, 3), Prop(P.Outward, 1)
    strength, heat = Prop(P.Strength, 1), Prop(P.Heat, 1)

    def __init__(self, *, form: str = "disc", size=(1.0, 1.0, 1.0), unrest: float = .25, of: tuple[Node, ...] | None = None, **kw):
        super().__init__(**kw)
        self.form, self.size, self.unrest, self.of = self.FORMS[form], tuple(map(float, size)), float(unrest), of


def among(said: Cloth | Smoke, made: dict) -> Cloth | Smoke:
    """The same of a copy: what was copied with it, `made` by the original's id, is what it touches and hangs from."""
    of = lambda things: tuple(made.get(id(q), q) for q in things)  # noqa: E731
    if isinstance(said, Smoke):
        return replace(said, touches=of(said.touches))
    copies, pins = {id(q) for q in made.values()}, []
    for p in said.pins:
        if id(p) in made:
            p = made[id(p)]
        elif id(p) not in copies and id(p.held_to) in made:  # a garment's, which nobody has but its cloth
            p, was = Pin(p.points, made[id(p.held_to)], on=p.on, type_name=p.type_name), p
            p.strength, p.slack = was.base("strength"), was.base("slack")
        pins.append(p)
    return replace(said, touches=of(said.touches), met=of(said.met), pins=pins)


@dataclass(frozen=True)
class Smoke:
    """What is said of a Density that is smoke: `Density.smoke`. The numbers are package.fbs GasSolver's."""

    cell: float
    dark: float
    heavy: float = 0.0
    lasts: float = 0.0
    dries: float = 0.0
    cools: float = 0.8
    settle: float = 0.0  # seconds that it has been coming out when it is first seen
    touches: tuple[Node, ...] = ()
    draft: bool = False


class Bake(Tracker):
    """The run of one cloth, or of one smoke."""

    KIND = fb.NodeKind.Bake

    def __init__(self, gives: Surface | Density, winds: list[Wind], *, step: int, settle: int, **kw):
        super().__init__(**kw)
        self.gives, self.winds, self.step, self.settle = gives, winds, step, settle


def settle(core) -> None:
    """Before the wire is written: makes the run of each cloth and each smoke on the scene, of the winds that are there."""
    if not made:
        return
    nodes, stack = [], [core.root]
    while stack:
        n = stack.pop()
        nodes.append(n)
        stack.extend(reversed(n.children))
    winds = [n for n in nodes if isinstance(n, Wind)]
    frame = core.frame
    step = frame * max(1, math.ceil(FLICKS_PER_SECOND / frame / 30 - 1e-9))  # 24, 25 or 30 samples a second
    for n in nodes:
        cloth, smoke = (n.__dict__.get(name) for name in ("cloth", "smoke"))
        if cloth is None and smoke is None:
            continue
        blows = [w for w in winds if (w.only is None or n in w.only) and (w.exclude is None or n not in w.exclude)]
        if cloth is not None:
            seconds = cloth.settle if cloth.settle is not None else 2.0 if blows and cloth.pins else 0.0
            n.shape.step = step
            for pin in cloth.pins:
                if pin.parent is None:
                    core.root.add(pin)
        else:
            seconds, n.sample_step = smoke.settle, step
        run = Bake(n, blows, step=step, settle=math.ceil(seconds * FLICKS_PER_SECOND / step - 1e-6), type_name=n.type_name)
        run.site = n.site
        core.root.add(run)


def _skins(emitter, n: Node, things: tuple[Node, ...], does: str) -> list[Surface]:
    """The surfaces of the things that a cloth or a smoke `does` something with, each once, in the order it names them."""
    from .scene import SceneInvalid

    out = {}
    for named in things:
        if id(named) not in emitter.node_index:
            raise SceneInvalid(emitter._absent(f"what a {n.type_name.lower()} {does}", named), n.site)
        found, stack = False, [named]
        while stack:
            q = stack.pop()
            stack.extend(reversed(q.children))
            if isinstance(q, Surface) and q is not n:
                if q.__dict__.get("cloth") is not None:
                    raise NotImplementedError(f"P.{n.type_name}: that it {does} a cloth is not worked out yet")
                out[id(q)], found = q, True
        if not found:
            raise SceneInvalid(f"P.{n.type_name}: {named.type_name}, which it {does}, has no surface", n.site)
    return list(out.values())


def _numbers(emitter, a) -> int:
    return emitter.resource(emitter._flat_resource(fb.ColumnDataStart, [(fb.ColumnDataAddSingles, np.ascontiguousarray(a, np.float32).reshape(-1))], fb.ColumnDataEnd))


def _rows(emitter, a) -> int:
    return emitter.resource(emitter._flat_resource(fb.RowListStart, [(fb.RowListAddRows, np.ascontiguousarray(a, np.uint32))], fb.RowListEnd))


def write(emitter, n: Tracker) -> tuple[int, int]:
    """The kind of a Wind, a Pin, a Vent or a Bake, by the scene's emitter."""
    b = emitter.b
    if isinstance(n, Wind):
        fb.WindStart(b)
        fb.WindAddLumps(b, n.lumps)
        return n.KIND, fb.WindEnd(b)
    if isinstance(n, Pin):
        fb.PinStart(b)
        return n.KIND, fb.PinEnd(b)
    if isinstance(n, Vent):
        fb.VentStart(b)
        fb.VentAddForm(b, n.form)
        fb.VentAddSize(b, fb.CreateVec3(b, *n.size))
        fb.VentAddUnrest(b, n.unrest)
        return n.KIND, fb.VentEnd(b)
    reads = []

    def read(kind: int, what: int) -> None:
        fb.BakeReadStart(b)
        fb.BakeReadAddWhatType(b, kind)
        fb.BakeReadAddWhat(b, what)
        fb.BakeReadAddTo(b, 0)
        reads.append(fb.BakeReadEnd(b))

    for w in n.winds:
        fb.BakeWindStart(b)
        fb.BakeWindAddNode(b, emitter.node_index[id(w)])
        read(fb.BakeInput.BakeWind, fb.BakeWindEnd(b))
    cloth = isinstance(n.gives, Surface)
    said = n.gives.cloth if cloth else n.gives.smoke
    solver = (_cloth if cloth else _smoke)(emitter, n, read)
    for q in _skins(emitter, n.gives, (*said.touches, *said.met) if cloth else said.touches, "touches"):
        fb.BakeBodyStart(b)
        fb.BakeBodyAddNode(b, emitter.node_index[id(q)])
        read(fb.BakeInput.BakeBody, fb.BakeBodyEnd(b))
    reads = emitter.vector(fb.BakeStartReadsVector, reads)
    given = emitter.node_index[id(n.gives)]
    gives = b.CreateNumpyVector(np.array([given], np.uint32))
    fb.BakeStart(b)
    fb.BakeAddSolverType(b, fb.BakeSolver.ClothSolver if cloth else fb.BakeSolver.GasSolver)
    fb.BakeAddSolver(b, solver)
    fb.BakeAddReads(b, reads)
    if cloth:  # smoke lies in the scene, wherever it comes out
        fb.BakeAddSpace(b, given)
        fb.BakeAddCarry(b, said.inertia)
        if said.from_rest:
            fb.BakeAddFromRest(b, True)
    fb.BakeAddGravity(b, fb.CreateVec3(b, *GRAVITY))
    fb.BakeAddBegin(b, 0)
    fb.BakeAddStep(b, n.step)
    fb.BakeAddDraft(b, said.draft)
    fb.BakeAddSettle(b, n.settle)  # and as many steps as the scene is long: the build counts them
    fb.BakeAddMoments(b, 1)
    fb.BakeAddGives(b, gives)
    return n.KIND, fb.BakeEnd(b)


def _cloth(emitter, n: Bake, read) -> int:
    from .scene import SceneInvalid

    b, cloth, drawn = emitter.b, n.gives.cloth, n.gives.shape.constant
    held = drawn if cloth.over is None else cloth.over.order
    pattern, start = _numbers(emitter, cloth.pattern[held.triangles] if cloth.apart else held.source(cloth.pattern)), _numbers(emitter, cloth.start[held.numbers])
    layers = None if cloth.layers is None else _numbers(emitter, cloth.layers[held.triangles])
    at = np.empty(len(held.numbers), np.int64)
    at[held.numbers] = np.arange(len(held.numbers))
    own = None
    if cloth.over is not None:
        own = [_rows(emitter, held.vertices[held.indices].reshape(-1)), _rows(emitter, at[cloth.over.among[drawn.numbers]].reshape(-1)), _numbers(emitter, cloth.over.shares[drawn.numbers])]
    for h in cloth.pins:
        if h.held_to is not None and id(h.held_to) not in emitter.node_index:
            raise SceneInvalid(emitter._absent("what a cloth is pinned to", h.held_to), n.site)
        order = np.argsort(at[h.points])
        points = _rows(emitter, at[h.points][order])
        on = h.on and [_rows(emitter, h.on.among[order].reshape(-1)), _numbers(emitter, h.on.shares[order]), None if h.on.far is None else _numbers(emitter, h.on.far[order])]
        fb.BakePinStart(b)
        fb.BakePinAddNode(b, emitter.node_index[id(h)])
        fb.BakePinAddPoints(b, fb.CreateResourceRef(b, points))
        if h.held_to is not None:
            fb.BakePinAddWith(b, emitter.node_index[id(h.held_to)])
        if on:
            fb.BakePinAddAmong(b, fb.CreateResourceRef(b, on[0]))
            fb.BakePinAddShares(b, fb.CreateResourceRef(b, on[1]))
            if on[2] is not None:
                fb.BakePinAddFar(b, fb.CreateResourceRef(b, on[2]))
        read(fb.BakeInput.BakePin, fb.BakePinEnd(b))

    f = cloth.fabric
    fb.FabricStart(b)
    fb.FabricAddWeight(b, f.weight)
    fb.FabricAddStretchWarp(b, f.stretch[0])
    fb.FabricAddStretchWeft(b, f.stretch[1])
    fb.FabricAddShear(b, f.shear)
    fb.FabricAddBendWarp(b, f.bend[0])
    fb.FabricAddBendWeft(b, f.bend[1])
    fb.FabricAddFriction(b, f.friction)
    fb.FabricAddLoss(b, f.loss)
    fabric = fb.FabricEnd(b)
    fb.ClothPartStart(b)
    fb.ClothPartAddPattern(b, fb.CreateResourceRef(b, pattern))
    fb.ClothPartAddStart(b, fb.CreateResourceRef(b, start))
    fb.ClothPartAddFabric(b, fabric)
    if cloth.apart:
        fb.ClothPartAddOfCorners(b, True)
    if own is not None:
        fb.ClothPartAddFaces(b, fb.CreateResourceRef(b, own[0]))
        fb.ClothPartAddAmong(b, fb.CreateResourceRef(b, own[1]))
        fb.ClothPartAddShares(b, fb.CreateResourceRef(b, own[2]))
    if layers is not None:
        fb.ClothPartAddLayers(b, fb.CreateResourceRef(b, layers))
    parts = emitter.vector(fb.ClothSolverStartPartsVector, [fb.ClothPartEnd(b)])
    fb.ClothSolverStart(b)
    fb.ClothSolverAddParts(b, parts)
    return fb.ClothSolverEnd(b)


def _smoke(emitter, n: Bake, read) -> int:
    b, smoke = emitter.b, n.gives.smoke
    for v in n.gives.children:
        if not isinstance(v, Vent):
            continue
        of = None if v.of is None else [emitter.node_index[id(q)] for q in _skins(emitter, n.gives, v.of, "comes off")]
        of = None if of is None else b.CreateNumpyVector(np.array(of, np.uint32))
        fb.BakeVentStart(b)
        fb.BakeVentAddNode(b, emitter.node_index[id(v)])
        if of is not None:
            fb.BakeVentAddOf(b, of)
        fb.BakeVentAddAhead(b, smoke.settle)
        read(fb.BakeInput.BakeVent, fb.BakeVentEnd(b))
    fb.GasSolverStart(b)
    for name in ("cell", "dark", "heavy", "lasts", "dries", "cools"):
        getattr(fb, "GasSolverAdd" + name.capitalize())(b, float(getattr(smoke, name)))
    return fb.GasSolverEnd(b)


# What a smoke is before it has been worked out: a file with nothing in it (cpp/ir/include/palladion/ir/field_block.h).
_NOTHING = b"palladion.field/1".ljust(24, b"\0") + np.array([0, 0, 1], "<u4").tobytes() + np.array([1, 0], "<f4").tobytes() + bytes(4) + np.array([1] * 4 + [0] * 4, "<f4").tobytes()
_NOTHING = (_NOTHING.ljust(24 + 24 + 32 + 32, b"\0") + np.uint64(512).tobytes()).ljust(512, b"\0")


def no_smoke() -> tuple[bytes, int]:
    """The digest and the size of that file, which is then in the store."""
    from .shapes import kept, store

    where = store()
    blob = where.put_bytes(_NOTHING)
    digest = blob.removeprefix("sha256:")
    kept[digest] = where.get(blob)
    return bytes.fromhex(digest), len(_NOTHING)


def gas(emitter, n: Density) -> int:
    """package.fbs GasOf of a Density that is smoke."""
    b, at = emitter.b, emitter.blob_of(no_smoke()[0].hex())
    fb.GasMomentStart(b)
    fb.GasMomentAddBricks(b, at)
    samples = emitter.vector(fb.GasOfStartSamplesVector, [fb.GasMomentEnd(b)])
    fb.GasOfStart(b)
    fb.GasOfAddSamples(b, samples)
    fb.GasOfAddSampleStep(b, n.sample_step)
    return fb.GasOfEnd(b)
