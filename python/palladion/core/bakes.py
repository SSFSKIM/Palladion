"""Simulations (package.fbs Bake, Wind, Pin): what is worked out once, moment after moment, and then drawn as an author's own
samples are. Here a scene's cloths, smokes and liquids become what a package says of them (`settle`); the engine works them out."""

from __future__ import annotations

import hashlib
import math
from dataclasses import dataclass, field, fields, replace

import numpy as np

from palladion.ir import schema_fb as fb

from .fields import SampledField
from .nodes import Density, Group, Node, Prop, Surface, Tracker
from .tables import Copies, Table
from .timing import FLICKS_PER_SECOND

P = fb.PropertyId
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
    """Where smoke comes out, a child of the smoke's Density, or a liquid. Its form is a "ball" of the radius `size[0]`, a "disc" of that radius and twice
    `size[1]` high along z, or a "box" of twice `size`; or the skins of all that `of` holds."""

    KIND = fb.NodeKind.Vent
    NAMES = ("of",)
    FORMS = {"ball": fb.VentForm.Ball, "disc": fb.VentForm.Disc, "box": fb.VentForm.Box}
    velocity, outward = Prop(P.Velocity, 3), Prop(P.Outward, 1)
    strength, heat = Prop(P.Strength, 1), Prop(P.Heat, 1)

    def __init__(self, *, form: str = "disc", size=(1.0, 1.0, 1.0), unrest: float = .25, patches: float = 0, of: tuple[Node, ...] | None = None, **kw):
        super().__init__(**kw)
        self.form, self.size, self.unrest, self.patches, self.of = self.FORMS[form], tuple(map(float, size)), float(unrest), float(patches), of


def among(said: Cloth | Smoke | Liquid | Piece, made: dict) -> Cloth | Smoke | Liquid | Piece:
    """The same of a copy: what was copied with it, `made` by the original's id, is what it touches and hangs from."""
    of = lambda things: tuple(made.get(id(q), q) for q in things)  # noqa: E731
    if isinstance(said, Piece):
        return replace(said, breaks=tuple(replace(q, other=made.get(id(q.other), q.other)) for q in said.breaks), beside=of(said.beside))
    if isinstance(said, Smoke):
        return replace(said, touches=of(said.touches))
    if isinstance(said, Liquid):
        return replace(said, touches=of(said.touches), taps=of(said.taps), fills=tuple(replace(f, of=of(f.of)) for f in said.fills))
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


@dataclass(frozen=True)
class Fill:
    """Where a liquid is as it begins: package.fbs LiquidFill."""

    of: tuple[Node, ...]
    whole: bool = False
    litres: float = 0.
    level: float = 0.


@dataclass(frozen=True, eq=False)
class OfSea:
    """The part of an open sea that is worked out: package.fbs LiquidSea. `thin`: the surface of what of it is thin, which is seen through."""

    wide: tuple[float, float, float]
    waves: np.ndarray  # n x 6
    lots: tuple[int, ...]
    of: tuple[Tracker, ...]
    top: SampledField
    thin: Surface
    level: float = 0.
    depth: float = 1e5
    high: float = 0.


@dataclass(frozen=True)
class Stuff:
    """What keeps its shape until too much is asked of it: package.fbs HeapStuff. Pascals."""

    friction: float = .6
    cohesion: float = 0.
    pull: float = 0.
    cap: float = 0.
    hard: float = 0.
    brittle: float = 0.
    lump: float = 0.
    rough: float = .6
    clings: float = 0.


@dataclass(frozen=True)
class Liquid:
    """What is said of a surface that is a liquid's: `Surface.liquid`. The numbers are package.fbs LiquidSolver's."""

    cell: float
    fills: tuple[Fill, ...]
    weight: float = 1000.
    tension: float = 0.
    thick: float = 0.  # pascal seconds
    wets: float = .7  # the cosine of the angle in which it meets what it touches
    settle: float = 0.  # seconds before the scene begins
    touches: tuple[Node, ...] = ()
    taps: tuple[Vent, ...] = ()  # and what more of it comes out of
    draft: bool = False
    sea: OfSea | None = None  # in place of `fills`
    heap: Stuff | None = None  # of no liquid at all


@dataclass(eq=False)
class Loose:
    """What holds for a run of stiff bodies: those that name it are in it together."""

    touches: tuple[Node, ...]
    stuffs: dict[int, tuple[float, float]]  # by the id of a node that is touched, its friction and its bounce, where they are said
    named: object = None  # the handle, which keeps those ids
    joints: list[Joint] = field(default_factory=list)


@dataclass(frozen=True, eq=False)
class Joint:
    """Two that hold together: package.fbs StiffJoint."""

    a: Node
    b: Node | None
    places: np.ndarray  # n x 6, in a's own space and in b's
    slack: float = 0.
    bears: float = 0.
    knock: float = 0.
    area: float = 0.
    way: tuple[float, float, float] | None = None
    slows: float = 0.
    eases: float = 0.
    meets: bool = False
    a_row: int | None = None  # of copies, which
    b_row: int | None = None


@dataclass(frozen=True, eq=False)
class Break:
    """What a piece of a thing has in common with another: some places of it, in the space that both lie in, which way the piece lies from the other there,
    and how large it is."""

    other: Node
    places: np.ndarray
    way: tuple[float, float, float]
    area: float


@dataclass(frozen=True, eq=False)
class Piece:
    """What is said of a node that is one of the pieces of a thing: `Node.piece`. It has its breaks from those that come after it, and names all that it
    lies beside, who name it: a copy of one piece alone still names the others, and none of them it."""

    breaks: tuple[Break, ...]
    beside: tuple[Node, ...]
    holds: float | None = None  # metres a second at which it begins to break from them where it hits something hard; None: its kind says it


@dataclass(eq=False)
class Thing:
    """What is said of a node that is loose: `Node.loose`. The numbers are package.fbs StiffThing's."""

    run: Loose
    density: float
    friction: float
    bounce: float
    roll: float
    mass: float | None = None
    goes: tuple[float, ...] | None = None  # as it is let go: its speed and its spin
    middle: tuple[float, ...] | None = None
    pin: Pin | None = None
    copied: Copied | None = None  # of a Copies: its rows, each of which is loose by itself


@dataclass(frozen=True)
class Look:
    """Those rows of loose copies that look alike but for how large they are."""

    of: Node  # what is copied
    stuff: tuple[float, float, float, float]  # its density, its friction, its bounce and how it rolls
    size: tuple[float, float, float]
    rows: np.ndarray
    sizes: np.ndarray  # and of each, how many times as large


@dataclass(eq=False)
class Copied:
    columns: tuple[str, str, str, str]  # of their table, what a run gives: place, turn, speed and spin
    starts: np.ndarray  # n x 7, a place and a turn
    looks: list[Look]
    goes: np.ndarray | None = None  # n x 6
    masses: np.ndarray | None = None


class Bake(Tracker):
    """The run of one cloth, of one smoke, of one liquid, or of stiff bodies: then `gives` are their tables, and `things` each with the node that leads it, none of copies."""

    KIND = fb.NodeKind.Bake

    def __init__(self, gives: Surface | Density | tuple[Table, ...], winds: list[Wind], *, step: int, settle: int, things: tuple[tuple[Node, Node | None], ...] = (), beside: Bake | None = None, **kw):
        super().__init__(**kw)
        self.gives, self.winds, self.step, self.settle, self.things = gives, winds, step, settle, things
        self.beside = beside  # of a cloth or a liquid, the stiff bodies' that it meets, which are worked out with it; and of these the other's


def _let_loose(core, run: Loose, things: list[Node]) -> Bake:
    """The run of stiff bodies: each goes by its row of a table, and until it is let go as another node does, which takes over how the scene moves it."""
    from .scene import SceneInvalid

    space = things[0].parent
    if odd := next((n for n in things if n.parent is not space), None):
        raise SceneInvalid(f"P.Loose: {things[0].type_name} and {odd.type_name} don't lie in the same group: what is loose together goes in one space. Add them all to the scene itself", odd.site)
    step = core.frame * max(1, math.ceil(FLICKS_PER_SECOND / core.frame / 60 - 1e-9))  # what is knocked turns at once: a sample a frame up to 60 a second
    copied = [n for n in things if n.loose.copied is not None]
    for n in things:
        if (pin := n.loose.pin) is not None and pin.parent is None:
            core.root.add(pin)
    for n in copied:
        _place_copies(n, step)
    tables, leads = tuple(n.table for n in copied), []
    if singles := [n for n in things if n.loose.copied is None]:
        table, leads = _let_go_by_rows(core, space, singles, step)
        tables = (table, *tables)
    bake = Bake(tables, [], step=step, settle=0, things=(*zip(singles, leads, strict=True), *((n, None) for n in copied)), type_name="Loose")
    bake.site = things[0].site
    core.root.add(bake)
    return bake


def _place_copies(n: Copies, step: int) -> None:
    from palladion import expr as X

    from .scene import SceneInvalid

    names = ("translation", "rotation", "angle", "scale")
    if any(n.clips(k) for k in names) or any(tuple(np.ravel(n.base(k))) != v for k, v in zip(names, ((0, 0, 0), (0, 0, 0, 1), (0,), (1, 1, 1)), strict=True)):
        raise SceneInvalid("P.Loose(copies): they are moved, turned or sized as a whole after they were made loose. Do that before", n.site)
    c = n.loose.copied
    n.table.step, n.table.value = step, X.time()
    still = np.zeros((len(c.starts), 3), np.float32)
    n.table.sample(dict(zip(c.columns, (c.starts[:, :3], c.starts[:, 3:], still, still), strict=True)))


def _let_go_by_rows(core, space: Node, things: list[Node], step: int) -> tuple[Table, list[Node]]:
    """The table of things that are none's copies, and what leads each: they go by its rows."""
    from palladion import expr as X

    table = Table(len(things), step=step, type_name="Loose")
    table.sampled("place", 3, "place", rate="speed"), table.sampled("turn", 4, "turn", rate="spin"), table.sampled("speed", 3), table.sampled("spin", 3)
    still = np.zeros((len(things), 3), np.float32)
    table.sample(dict(place=still, turn=np.tile(np.float32([0, 0, 0, 1]), (len(things), 1)), speed=still, spin=still))
    table.site = things[0].site
    space.add(table)
    leads = []
    for row, n in enumerate(things):
        lead = Group(type_name="Lead")
        lead.site = n.site
        space.add(lead)
        n.give(lead, ("translation", "rotation", "angle"))
        place, turn = ([table.cell(name, k, row=row) for k in range(width)] for name, width in (("place", 3), ("turn", 4)))
        if (c := n.loose.middle) is not None:  # the row's place is that of its middle
            x, y, z, w = turn
            t = [2 * (y * c[2] - z * c[1]), 2 * (z * c[0] - x * c[2]), 2 * (x * c[1] - y * c[0])]
            off = [c[0] + w * t[0] + y * t[2] - z * t[1], c[1] + w * t[1] + z * t[0] - x * t[2], c[2] + w * t[2] + x * t[1] - y * t[0]]
            place = [a - b for a, b in zip(place, off, strict=True)]
        pin = n.loose.pin
        if pin is not None:
            held = pin.read("strength") > 0
            place = [X.where(held, lead.read("translation", k), v) for k, v in enumerate(place)]
            q, half = [lead.read("rotation", k) for k in range(4)], .5 * lead.read("angle")
            if "angle" in lead.stated_properties() or lead.clips("angle"):  # the turn, and after it the angle about its own z
                s, r = X.sin(half), X.cos(half)
                q = [q[0] * r + q[1] * s, q[1] * r - q[0] * s, q[2] * r + q[3] * s, q[3] * r - q[2] * s]
            turn = [X.where(held, a, b) for a, b in zip(q, turn, strict=True)]
        n.translation, n.rotation = tuple(place), tuple(turn)
        leads.append(lead)
    return table, leads


def moves(root: Node) -> bool:
    """Whether a simulation moves anything of a scene."""
    stack = [root] if made else []
    while stack:
        n = stack.pop()
        if any(n.__dict__.get(name) is not None for name in ("cloth", "smoke", "liquid", "loose")):
            return True
        stack.extend(n.children)
    return False


def settle(core) -> None:
    """Before the wire is written: makes the run of each cloth, each smoke, each liquid and all that is loose together, of the winds that are there."""
    if not made:
        return
    nodes, stack = [], [core.root]
    while stack:
        n = stack.pop()
        nodes.append(n)
        stack.extend(reversed(n.children))
    winds = [n for n in nodes if isinstance(n, Wind)]
    loose: dict[int, list[Node]] = {}
    for n in nodes:
        if (thing := n.__dict__.get("loose")) is not None:
            loose.setdefault(id(thing.run), []).append(n)
    cloths = [n for n in nodes if n.__dict__.get("cloth") is not None or n.__dict__.get("liquid") is not None]
    beside = _together(cloths, loose) if loose else {}
    runs = {run: _let_loose(core, things[0].loose.run, things) for run, things in loose.items()}
    frame = core.frame
    step = frame * max(1, math.ceil(FLICKS_PER_SECOND / frame / 30 - 1e-9))  # 24, 25 or 30 samples a second
    for n in nodes:
        cloth, smoke, liquid = (n.__dict__.get(name) for name in ("cloth", "smoke", "liquid"))
        if liquid is not None:
            _lies_in_the_scene(core, n)
            with_it = beside.get(id(n)) and runs[id(beside[id(n)][0].loose.run)]
            n.shape.step = with_it.step if with_it else step
            run = Bake(n, [], step=n.shape.step, settle=math.ceil(liquid.settle * FLICKS_PER_SECOND / n.shape.step - 1e-6), beside=with_it, type_name=n.type_name)
            run.site = n.site
            if liquid.sea is not None:
                liquid.sea.top.step = liquid.sea.thin.shape.step = n.shape.step
            if with_it:
                with_it.beside = run
            core.root.add(run)
        if cloth is None and smoke is None:
            continue
        blows = [w for w in winds if (w.only is None or n in w.only) and (w.exclude is None or n not in w.exclude)]
        with_it = beside.get(id(n)) and runs[id(beside[id(n)][0].loose.run)]
        its = with_it.step if with_it else step  # in one go they take the same steps, and what is knocked turns at once
        if cloth is not None:
            hangs = [p for p in cloth.pins if p.clips("slack") or not (isinstance(p.base("slack"), (int, float)) and p.base("slack") > 0)]  # what is only on loose ropes would fall
            seconds = cloth.settle if cloth.settle is not None else 2.0 if blows and hangs else 0.0
            n.shape.step = its
            for pin in cloth.pins:
                if pin.parent is None:
                    core.root.add(pin)
        else:
            seconds, n.sample_step = smoke.settle, step
        run = Bake(n, blows, step=its, settle=math.ceil(seconds * FLICKS_PER_SECOND / its - 1e-6), beside=with_it, type_name=n.type_name)
        run.site = n.site
        if with_it:
            with_it.beside = run
        core.root.add(run)


def _lies_in_the_scene(core, n: Surface) -> None:
    """A liquid is where it is: what moves its vessel moves it by that, and whoever moves both would move it twice."""
    n.give(Group(type_name="Lead"), ("translation", "rotation", "angle", "scale", "skew"))
    if n.parent is not core.root:
        raise NotImplementedError(f"P.{n.type_name}: it lies in a group with a space of its own. Add it to the scene itself, and only what it fills to the group: it goes along by that")


def _together(cloths: list[Surface], loose: dict[int, list[Node]]) -> dict[int, tuple[Node, ...]]:
    """By a cloth's or a liquid's id, the loose things with which it is worked out in one go, if any: one of them is named by it, as what it meets or hangs from, or names it."""
    out, taken = {}, {}
    for n in cloths:
        liquid = n.__dict__.get("liquid")
        meets, pins = ((*liquid.touches, *(q for f in liquid.fills for q in f.of)), ()) if liquid is not None else ((*n.cloth.touches, *n.cloth.met), n.cloth.pins)
        named = {id(run := t.loose.run): run for q in (*meets, *(p.held_to for p in pins if p.held_to is not None)) if (t := _loose_at(q, loose)) is not None}
        for p in pins:
            if p.held_to is not None and isinstance(t := _loose_at(p.held_to, loose), Copies):
                raise NotImplementedError(f"P.{n.type_name}: it is pinned to {t.type_name}, of which there are many and all loose. Pin it to a thing that is loose by itself")
        for things in loose.values():
            if any(n is q or _in(n, q) for q in things[0].loose.run.touches):
                named[id(things[0].loose.run)] = things[0].loose.run
        if len(named) > 1:
            raise NotImplementedError(f"P.{n.type_name}: it meets the things of {len(named)} P.Loose. Things that meet one {'liquid' if liquid is not None else 'cloth'} meet each other too: name them all in one P.Loose")
        for run in named:
            if (other := taken.setdefault(run, n)) is not n:
                raise NotImplementedError(f"P.{n.type_name}: the loose things that it meets meet P.{other.type_name} too, and in one run there is one cloth or one liquid yet: "
                                          "make the two one, or leave these things out of the touches= of one")
            out[id(n)] = loose[run]
    return out


def _in(n: Node, q: Node) -> bool:
    return any(a is q for a in _above(n))


def _loose_at(q: Node, loose) -> Node | None:
    """A loose thing that a node is, is part of, or holds."""
    return next((a for a in _above(q) if a.__dict__.get("loose") is not None), None) or next((n for things in loose.values() for n in things if _in(n, q)), None)


def _skins(emitter, n: Node, things: tuple[Node, ...], does: str, but: frozenset = frozenset(), loose: Loose | None = None) -> list[Surface]:
    """The surfaces of the things that a run `does` something with, each once, in the order it names them, and none under the nodes of the ids `but`. Copies that
    are `loose` in that run are each there."""
    from .scene import SceneInvalid

    out = {}
    for named in things:
        if id(named) not in emitter.node_index:
            raise SceneInvalid(emitter._absent(f"what a {n.type_name.lower()} {does}", named), n.site)
        found, stack = False, [named]
        while stack:
            q = stack.pop()
            if id(q) in but:
                found = True
                continue
            stack.extend(reversed(q.children))
            if does != "has" and (copies := next((a for a in _above(q) if isinstance(a, Copies)), None)) is not None and (t := copies.__dict__.get("loose")) is not None and t.run is not loose:
                raise NotImplementedError(f"P.{n.type_name}: {copies.type_name}, which it {does}, are loose in a P.Loose of their own, and what acts on each other goes in one: name them all there")
            if isinstance(q, Surface) and q is not n:
                if q.__dict__.get("cloth") is not None:
                    raise NotImplementedError(f"P.{n.type_name}: that it {does} a cloth is not worked out yet")
                out[id(q)], found = q, True
        if not found:
            raise SceneInvalid(f"P.{n.type_name}: {named.type_name}, which it {does}, has no surface", n.site)
    return list(out.values())


def _above(n: Node):
    """It and all that holds it."""
    while n is not None:
        yield n
        n = n.parent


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
        fb.VentAddPatches(b, n.patches)
        return n.KIND, fb.VentEnd(b)
    if n.things:
        return n.KIND, _stiff(emitter, n)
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
    liquid = n.gives.__dict__.get("liquid")
    cloth = isinstance(n.gives, Surface) and liquid is None
    said = liquid or (n.gives.cloth if cloth else n.gives.smoke)
    solver = (_liquid if liquid else _cloth if cloth else _smoke)(emitter, n, read)
    around, loose = (*said.touches, *said.met) if cloth else said.touches, None
    if not isinstance(n.gives, Density) and n.beside is not None:
        things = [thing for thing, _ in n.beside.things]
        loose = things[0].loose.run
        if any(_in(n.gives, q) for q in loose.touches):
            around = (*around, *things)
    for q in _skins(emitter, n.gives, around, "touches", loose=loose):
        fb.BakeBodyStart(b)
        fb.BakeBodyAddNode(b, emitter.node_index[id(q)])
        read(fb.BakeInput.BakeBody, fb.BakeBodyEnd(b))
    reads = emitter.vector(fb.BakeStartReadsVector, reads)
    given = emitter.node_index[id(n.gives)]
    gives = b.CreateNumpyVector(np.array([given, *([emitter.node_index[id(q)] for q in (liquid.sea.top, liquid.sea.thin)] if liquid and liquid.sea is not None else [])], np.uint32))
    fb.BakeStart(b)
    fb.BakeAddSolverType(b, fb.BakeSolver.LiquidSolver if liquid else fb.BakeSolver.ClothSolver if cloth else fb.BakeSolver.GasSolver)
    fb.BakeAddSolver(b, solver)
    fb.BakeAddReads(b, reads)
    if cloth:  # smoke lies in the scene, wherever it comes out, and so does a liquid
        fb.BakeAddSpace(b, given)
        fb.BakeAddCarry(b, said.inertia)
        if said.from_rest:
            fb.BakeAddFromRest(b, True)
    fb.BakeAddGravity(b, fb.CreateVec3(b, *emitter.s.gravity))
    fb.BakeAddBegin(b, 0)
    fb.BakeAddStep(b, n.step)
    fb.BakeAddDraft(b, said.draft)
    fb.BakeAddSettle(b, n.settle)  # and as many steps as the scene is long: the build counts them
    fb.BakeAddMoments(b, 1)
    fb.BakeAddGives(b, gives)
    if n.beside is not None:
        fb.BakeAddWith(b, emitter.node_index[id(n.beside)])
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


def _stiff(emitter, n: Bake) -> int:
    b, at, run, reads = emitter.b, emitter.node_index, n.things[0][0].loose.run, []

    def read(kind: int, what: int, to: int = 0) -> None:
        fb.BakeReadStart(b)
        fb.BakeReadAddWhatType(b, kind)
        fb.BakeReadAddWhat(b, what)
        fb.BakeReadAddTo(b, to)
        reads.append(fb.BakeReadEnd(b))

    tables = {id(t): k for k, t in enumerate(n.gives)}
    for row, (thing, _) in enumerate(n.things):
        if (pin := thing.loose.pin) is not None:
            copied = thing.loose.copied
            points = _rows(emitter, [row] if copied is None else np.arange(len(copied.starts)))
            fb.BakePinStart(b)
            fb.BakePinAddNode(b, at[id(pin)])
            fb.BakePinAddPoints(b, fb.CreateResourceRef(b, points))
            read(fb.BakeInput.BakePin, fb.BakePinEnd(b), 0 if copied is None else tables[id(thing.table)])
    own = frozenset((*(id(thing) for thing, _ in n.things), *(() if n.beside is None else (id(n.beside.gives),))))
    for touched in run.touches:
        friction, bounce = run.stuffs.get(id(touched), (.5, .2))
        for q in _skins(emitter, n, (touched,), "touches", own):
            fb.BakeBodyStart(b)
            fb.BakeBodyAddNode(b, at[id(q)])
            fb.BakeBodyAddFriction(b, friction)
            fb.BakeBodyAddBounce(b, bounce)
            read(fb.BakeInput.BakeBody, fb.BakeBodyEnd(b))
    things = []
    for row, (thing, lead) in enumerate(n.things):
        said = thing.loose
        if said.copied is not None:
            things += _stiff_copies(emitter, n, thing, tables[id(thing.table)])
            continue
        of = b.CreateNumpyVector(np.array([at[id(q)] for q in _skins(emitter, n, (thing,), "has")], np.uint32))
        rows = b.CreateNumpyVector(np.array([row], np.uint32))
        goes, masses = (None if v is None else _numbers(emitter, v) for v in (said.goes, said.mass and (said.mass,)))
        fb.StiffThingStart(b)
        fb.StiffThingAddOf(b, of)
        fb.StiffThingAddWithin(b, at[id(thing)])
        fb.StiffThingAddRows(b, rows)
        fb.StiffThingAddLead(b, at[id(lead)])
        if goes is not None:
            fb.StiffThingAddGoes(b, fb.CreateResourceRef(b, goes))
        if masses is not None:
            fb.StiffThingAddMasses(b, fb.CreateResourceRef(b, masses))
        for add, v in ((fb.StiffThingAddDensity, said.density), (fb.StiffThingAddFriction, said.friction), (fb.StiffThingAddBounce, said.bounce), (fb.StiffThingAddRoll, said.roll)):
            add(b, v)
        if said.middle is not None:
            fb.StiffThingAddMiddle(b, fb.CreateVec3(b, *said.middle))
        things.append(fb.StiffThingEnd(b))
    things = emitter.vector(fb.StiffSolverStartThingsVector, things)
    joints = [_joint(emitter, n, q) for q in run.joints]
    joints = emitter.vector(fb.StiffSolverStartJointsVector, joints) if joints else None
    fb.StiffSolverStart(b)
    fb.StiffSolverAddThings(b, things)
    if joints is not None:
        fb.StiffSolverAddJoints(b, joints)
    solver = fb.StiffSolverEnd(b)
    reads = emitter.vector(fb.BakeStartReadsVector, reads)
    gives = b.CreateNumpyVector(np.array([at[id(t)] for t in n.gives], np.uint32))
    space = n.things[0][0].parent
    fb.BakeStart(b)
    fb.BakeAddSolverType(b, fb.BakeSolver.StiffSolver)
    fb.BakeAddSolver(b, solver)
    fb.BakeAddReads(b, reads)
    if id(space) in at:
        fb.BakeAddSpace(b, at[id(space)])
    fb.BakeAddGravity(b, fb.CreateVec3(b, *emitter.s.gravity))
    fb.BakeAddBegin(b, 0)
    fb.BakeAddStep(b, n.step)
    fb.BakeAddMoments(b, 1)
    fb.BakeAddGives(b, gives)
    return fb.BakeEnd(b)


def _joint(emitter, n: Bake, q: Joint) -> int:
    from .scene import SceneInvalid

    b, at = emitter.b, emitter.node_index
    for end in (q.a, q.b):
        if end is not None and id(end) not in at:
            raise SceneInvalid(emitter._absent("what holds to another thing of a P.Loose", end), n.site)
    places = _numbers(emitter, q.places)
    fb.StiffJointStart(b)
    fb.StiffJointAddA(b, at[id(q.a)])
    if q.b is not None:
        fb.StiffJointAddB(b, at[id(q.b)])
    fb.StiffJointAddPlaces(b, fb.CreateResourceRef(b, places))
    for add, v in ((fb.StiffJointAddSlack, q.slack), (fb.StiffJointAddBears, q.bears), (fb.StiffJointAddKnock, q.knock), (fb.StiffJointAddArea, q.area), (fb.StiffJointAddSlows, q.slows), (fb.StiffJointAddEases, q.eases)):
        if v:
            add(b, v)
    if q.way is not None:
        fb.StiffJointAddWay(b, fb.CreateVec3(b, *q.way))
    if q.meets:
        fb.StiffJointAddMeets(b, True)
    if q.a_row is not None:
        fb.StiffJointAddARow(b, q.a_row)
    if q.b_row is not None:
        fb.StiffJointAddBRow(b, q.b_row)
    return fb.StiffJointEnd(b)


def _stiff_copies(emitter, n: Bake, thing: Copies, to: int) -> list[int]:
    b, said, out = emitter.b, thing.loose.copied, []
    for look in said.looks:
        of = b.CreateNumpyVector(np.array([emitter.node_index[id(q)] for q in _skins(emitter, n, (look.of,), "has")], np.uint32))
        rows = b.CreateNumpyVector(look.rows.astype(np.uint32))
        starts, goes, masses = (None if v is None else _numbers(emitter, v[look.rows]) for v in (said.starts, said.goes, said.masses))
        sizes = None if (look.sizes == 1).all() else _numbers(emitter, look.sizes)
        fb.StiffThingStart(b)
        fb.StiffThingAddOf(b, of)
        fb.StiffThingAddWithin(b, emitter.node_index[id(thing)])
        fb.StiffThingAddTo(b, to)
        fb.StiffThingAddRows(b, rows)
        for add, ref in ((fb.StiffThingAddStarts, starts), (fb.StiffThingAddGoes, goes), (fb.StiffThingAddMasses, masses), (fb.StiffThingAddSizes, sizes)):
            if ref is not None:
                add(b, fb.CreateResourceRef(b, ref))
        for add, v in zip((fb.StiffThingAddDensity, fb.StiffThingAddFriction, fb.StiffThingAddBounce, fb.StiffThingAddRoll), look.stuff, strict=True):
            add(b, v)
        if look.size != (1, 1, 1):
            fb.StiffThingAddSize(b, fb.CreateVec3(b, *look.size))
        out.append(fb.StiffThingEnd(b))
    return out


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


def _liquid(emitter, n: Bake, read) -> int:
    from .scene import SceneInvalid

    b, liquid, fills = emitter.b, n.gives.liquid, []
    for v in liquid.taps:
        if id(v) not in emitter.node_index:
            raise SceneInvalid(emitter._absent("the tap that a liquid comes out of", v.parent or v), n.site)
        fb.BakeVentStart(b)
        fb.BakeVentAddNode(b, emitter.node_index[id(v)])
        read(fb.BakeInput.BakeVent, fb.BakeVentEnd(b))
    for f in liquid.fills:
        of = b.CreateNumpyVector(np.array([emitter.node_index[id(q)] for q in _skins(emitter, n.gives, f.of, "fills")], np.uint32))
        fb.LiquidFillStart(b)
        fb.LiquidFillAddOf(b, of)
        fb.LiquidFillAddWhole(b, f.whole)
        fb.LiquidFillAddLitres(b, f.litres)
        fb.LiquidFillAddLevel(b, f.level)
        fills.append(fb.LiquidFillEnd(b))
    fills = emitter.vector(fb.LiquidSolverStartFillsVector, fills)
    sea = None if liquid.sea is None else _sea(emitter, liquid.sea)
    if liquid.heap is not None:
        fb.HeapStuffStart(b)
        for f in fields(liquid.heap):
            getattr(fb, f"HeapStuffAdd{f.name.capitalize()}")(b, float(getattr(liquid.heap, f.name)))
        heap = fb.HeapStuffEnd(b)
    fb.LiquidSolverStart(b)
    fb.LiquidSolverAddCell(b, liquid.cell)
    fb.LiquidSolverAddWeight(b, liquid.weight)
    fb.LiquidSolverAddTension(b, liquid.tension)
    fb.LiquidSolverAddWets(b, liquid.wets)
    fb.LiquidSolverAddThick(b, liquid.thick)
    fb.LiquidSolverAddFills(b, fills)
    if sea is not None:
        fb.LiquidSolverAddSea(b, sea)
    if liquid.heap is not None:
        fb.LiquidSolverAddHeap(b, heap)
    return fb.LiquidSolverEnd(b)


def _sea(emitter, s: OfSea) -> int:
    b, waves = emitter.b, _numbers(emitter, s.waves)
    lots, of = (b.CreateNumpyVector(np.array(v, np.uint32)) for v in (s.lots, [emitter.node_index[id(t)] for t in s.of]))
    fb.LiquidSeaStart(b)
    fb.LiquidSeaAddLevel(b, s.level)
    fb.LiquidSeaAddDepth(b, s.depth)
    fb.LiquidSeaAddHigh(b, s.high)
    fb.LiquidSeaAddWide(b, fb.CreateVec3(b, *s.wide))
    fb.LiquidSeaAddWaves(b, fb.CreateResourceRef(b, waves))
    fb.LiquidSeaAddLots(b, lots)
    fb.LiquidSeaAddOf(b, of)
    fb.LiquidSeaAddTop(b, emitter.node_index[id(s.top)])
    return fb.LiquidSeaEnd(b)


def goes_by(root: Node) -> list[Tracker]:
    """The trackers that the liquids under `root` go by, which nothing else need read."""
    out, stack = [], [root] if made else []
    while stack:
        n = stack.pop()
        if (liquid := n.__dict__.get("liquid")) is not None and liquid.sea is not None:
            out += [*liquid.sea.of, liquid.sea.top]
        stack.extend(n.children)
    return out


# What a smoke is before it has been worked out: a file with nothing in it (cpp/ir/include/palladion/ir/field_block.h).
_NOTHING = b"palladion.field/1".ljust(24, b"\0") + np.array([0, 0, 1], "<u4").tobytes() + np.array([1, 0], "<f4").tobytes() + bytes(4) + np.array([1] * 4 + [0] * 4, "<f4").tobytes()
_NOTHING = (_NOTHING.ljust(24 + 24 + 32 + 32, b"\0") + np.uint64(512).tobytes()).ljust(512, b"\0")


def no_smoke() -> tuple[bytes, int]:
    """The digest and the size of that file, which is then in the store."""
    from . import stored

    digest = hashlib.sha256(_NOTHING).hexdigest()
    stored.put(stored.store(), digest, _NOTHING)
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
