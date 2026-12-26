"""Simulations (package.fbs Bake, Wind, Pin): what is worked out once, moment after moment, and then drawn as an author's own
samples are. Here a scene's things that give way become what a package says of them (`settle`); the engine works them out."""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

from palladion.ir import schema_fb as fb

from .nodes import Node, Prop, Surface, Tracker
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

    def __init__(self, points: np.ndarray, held_to: Node | None = None, **kw):
        super().__init__(**kw)
        self.points, self.held_to = points, held_to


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
class Cloth:
    """What is said of a surface that is cloth: `Surface.cloth`. Its points are `Surface.shape`'s, at the start."""

    pattern: np.ndarray  # n x 2, or faces x 3 x 2 where a seam's two sides lie apart
    start: np.ndarray  # n x 3
    fabric: Fabric
    inertia: float = 1.0  # how much of the way and the turning of what it lies in it feels
    settle: float | None = None  # seconds before the scene begins; None: some, where a wind blows on it
    layers: np.ndarray | None = None  # faces x 2, in the author's order
    pins: list[Pin] = field(default_factory=list)
    draft: bool = False  # its points lie further apart than its fabric asks, for a quick look
    touches: tuple[Node, ...] = ()  # what it can't go through: every surface of each
    faces: np.ndarray | None = None  # n x 3, of the author's points
    area: float = 0.0  # m2


class Bake(Tracker):
    KIND = fb.NodeKind.Bake

    def __init__(self, surface: Surface, winds: list[Wind], *, step: int, settle: int, **kw):
        super().__init__(**kw)
        self.surface, self.winds, self.step, self.settle = surface, winds, step, settle


def settle(core) -> None:
    """Before the wire is written: makes the run of each cloth on the scene, of the winds that are there."""
    if not made:
        return
    nodes, stack = [], [core.root]
    while stack:
        n = stack.pop()
        nodes.append(n)
        stack.extend(reversed(n.children))
    cloths = [n for n in nodes if isinstance(n, Surface) and n.__dict__.get("cloth") is not None]
    winds = [n for n in nodes if isinstance(n, Wind)]
    frame = core.frame
    step = frame * max(1, math.ceil(FLICKS_PER_SECOND / frame / 30 - 1e-9))  # 24, 25 or 30 samples a second
    for n in cloths:
        blows = [w for w in winds if (w.only is None or n in w.only) and (w.exclude is None or n not in w.exclude)]
        seconds = n.cloth.settle if n.cloth.settle is not None else 2.0 if blows and n.cloth.pins else 0.0
        n.shape.step = step
        run = Bake(n, blows, step=step, settle=round(seconds * FLICKS_PER_SECOND / step), type_name=n.type_name)
        run.site = n.site
        for pin in n.cloth.pins:
            if pin.parent is None:
                core.root.add(pin)
        core.root.add(run)


def _bodies(emitter, n: Surface) -> list[Surface]:
    """The surfaces that a cloth touches, each once, in the order it names them."""
    from .scene import SceneInvalid

    out = {}
    for named in n.cloth.touches:
        if id(named) not in emitter.node_index:
            raise SceneInvalid(emitter._absent("what a cloth touches", named), n.site)
        found, stack = False, [named]
        while stack:
            q = stack.pop()
            stack.extend(reversed(q.children))
            if isinstance(q, Surface) and q is not n:
                if q.__dict__.get("cloth") is not None:
                    raise NotImplementedError("P.Cloth(touches=...): a cloth that touches another is not worked out yet")
                out[id(q)], found = q, True
        if not found:
            raise SceneInvalid(f"P.Cloth(touches=...): {named.type_name} has no surface for a cloth to lie on", n.site)
    return list(out.values())


def _numbers(emitter, a) -> int:
    return emitter.resource(emitter._flat_resource(fb.ColumnDataStart, [(fb.ColumnDataAddSingles, np.ascontiguousarray(a, np.float32).reshape(-1))], fb.ColumnDataEnd))


def _rows(emitter, a) -> int:
    return emitter.resource(emitter._flat_resource(fb.RowListStart, [(fb.RowListAddRows, np.ascontiguousarray(a, np.uint32))], fb.RowListEnd))


def write(emitter, n: Tracker) -> tuple[int, int]:
    """The kind of a Wind, a Pin or a Bake, by the scene's emitter."""
    b = emitter.b
    if isinstance(n, Wind):
        fb.WindStart(b)
        fb.WindAddLumps(b, n.lumps)
        return n.KIND, fb.WindEnd(b)
    if isinstance(n, Pin):
        fb.PinStart(b)
        return n.KIND, fb.PinEnd(b)
    from .scene import SceneInvalid

    cloth, held = n.surface.cloth, n.surface.shape.constant
    of_vertices = held.source(cloth.pattern)
    pattern, start = _numbers(emitter, of_vertices), _numbers(emitter, cloth.start[held.numbers])
    layers = None if cloth.layers is None else _numbers(emitter, cloth.layers[held.triangles])
    at = np.empty(len(held.numbers), np.int64)
    at[held.numbers] = np.arange(len(held.numbers))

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
    for h in cloth.pins:
        if h.held_to is not None and id(h.held_to) not in emitter.node_index:
            raise SceneInvalid(emitter._absent("what a cloth is pinned to", h.held_to), n.site)
        points = _rows(emitter, np.sort(at[h.points]))
        fb.BakePinStart(b)
        fb.BakePinAddNode(b, emitter.node_index[id(h)])
        fb.BakePinAddPoints(b, fb.CreateResourceRef(b, points))
        if h.held_to is not None:
            fb.BakePinAddWith(b, emitter.node_index[id(h.held_to)])
        read(fb.BakeInput.BakePin, fb.BakePinEnd(b))

    for q in _bodies(emitter, n.surface):
        fb.BakeBodyStart(b)
        fb.BakeBodyAddNode(b, emitter.node_index[id(q)])
        read(fb.BakeInput.BakeBody, fb.BakeBodyEnd(b))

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
    if layers is not None:
        fb.ClothPartAddLayers(b, fb.CreateResourceRef(b, layers))
    parts = emitter.vector(fb.ClothSolverStartPartsVector, [fb.ClothPartEnd(b)])
    fb.ClothSolverStart(b)
    fb.ClothSolverAddParts(b, parts)
    solver = fb.ClothSolverEnd(b)
    reads = emitter.vector(fb.BakeStartReadsVector, reads)
    space = emitter.node_index[id(n.surface)]
    gives = b.CreateNumpyVector(np.array([space], np.uint32))
    fb.BakeStart(b)
    fb.BakeAddSolverType(b, fb.BakeSolver.ClothSolver)
    fb.BakeAddSolver(b, solver)
    fb.BakeAddReads(b, reads)
    fb.BakeAddSpace(b, space)
    fb.BakeAddCarry(b, cloth.inertia)
    fb.BakeAddGravity(b, fb.CreateVec3(b, *GRAVITY))
    fb.BakeAddBegin(b, 0)
    fb.BakeAddStep(b, n.step)
    fb.BakeAddDraft(b, n.surface.cloth.draft)
    fb.BakeAddSettle(b, n.settle)  # and as many steps as the scene is long: the build counts them
    fb.BakeAddMoments(b, 1)
    fb.BakeAddGives(b, gives)
    return n.KIND, fb.BakeEnd(b)
