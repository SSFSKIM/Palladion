"""Splashes: the part of a sea that is worked out as a liquid (`P.Liquid(sea, touches=...)`), as its script says it and as the sea's sheet and
material go over into it (`docs/doperpowers/specs/2026-12-28-wakes-and-splashes.md`)."""

from __future__ import annotations

import math
from dataclasses import dataclass, field, replace

import numpy as np

from palladion import expr as X
from palladion.core import bakes
from palladion.core import nodes as N
from palladion.core.fields import Axis, SampledField

from . import afloat, riding, wakes

MOST = 4  # in one sea, as water.slang has them
FINE, DRAFT, LEAST = 120, 48, 24  # cells across the shorter side of the box; LEAST as cpp/sim has it
RING, EASE = 2, .16  # cells at the box's sides that are the sea's, and how wide the rim is that is drawn towards it (cpp/sim/src/liquid)


@dataclass(eq=False)
class Part:
    """Which part of a sea: about `things`, or about `around`, a place or a thing; `size`: along x, along y and downwards, as far as it is said."""

    things: list
    around: object
    size: tuple
    finest: float | None
    draft: bool
    thin: object = None  # the surface of what of it is thin, which is seen through
    middle: list = field(default_factory=lambda: [N.Tracker(type_name="Splash") for _ in range(2)])
    there: N.Tracker = field(default_factory=lambda: N.Tracker(type_name="Splash"))  # 1 while it is seen, else 0: the sheet is whole then
    drift: list = field(default_factory=lambda: [N.Tracker(type_name="Splash") for _ in range(2)])
    lots: list = field(default_factory=list)
    made: tuple = ()  # (what it was made from, the core's record of it)

    # -- how large it is, by its things as the script has them ------------------------------------
    def wide(self) -> tuple[tuple[float, float, float], float]:
        """The box's sides, and its cells."""
        w, long, deep = (*self.size, None, None, None)[:3]
        if w is None or deep is None:
            hull = wakes.hull_of(riding._parts(self._about()), riding._extent) if self._about() is not None else None
            if hull is None:
                raise ValueError("P.Liquid(sea): how large what it touches is isn't known as the film begins, so say how much of the sea is worked out, "
                                 "size=(along x, along y, how deep), in metres")
            a, b = 2 * hull.half[0], 2 * hull.half[1]
            if _turns(self._about()):
                a = b = max(a, b)
            short = min(a, b)
            more = 2.5 * short * math.sqrt(short / max(a, b))
            w, long = (a + 2 * more, b + 2 * more) if w is None else (w, long)
            deep = hull.high - hull.low + more if deep is None else deep
        long = w if long is None else long
        cell = self.finest or min(w, long) / (DRAFT if self.draft else FINE)
        return (float(w), float(long), float(deep)), float(cell)

    def _about(self):
        from palladion.mobject.handle import Mobject

        return self.around if isinstance(self.around, Mobject) else self.things[0] if self.things else None

    # -- what is told of it to the solver, the sheet and the material -------------------------------
    def of_sea(self, sea, top: float) -> bakes.OfSea:
        """The core's record of it; `top`: how high the sea's crests go at most."""
        wide, cell = self.wide()
        depth = min(sea._story.states[0].depth, 1e5)
        groups = sea._groups(afloat.Body())
        key = (wide, cell, depth, top, *((id(w), len(sets)) for w, sets in groups))
        if not self.made or self.made[0] != key:
            waves, lots = [], []
            for w, sets in groups:
                r = w.rows[np.hypot(w.rows[:, 0], w.rows[:, 1]) * 4 * cell < 2 * math.pi]  # of shorter ones its cells know nothing
                for j in range(len(sets)):
                    its = np.column_stack([r[:, :3], np.full(len(r), w.chop), r[:, 3 + 2 * j], r[:, 4 + 2 * j]])
                    its = its[np.hypot(its[:, 4], its[:, 5]) > 0]
                    waves.append(its), lots.append(len(its))
            nx, ny = (max(math.ceil(v / cell - 1e-6), LEAST) for v in wide[:2])
            field = SampledField(Axis(nx, .5 * cell, cell, "repeat"), Axis(ny, .5 * cell, cell, "repeat"), step=1, time=X.time(), type_name="Splashed")
            field.sampled("top", 3)
            field.sample(dict(top=np.zeros((ny, nx, 3), np.float32)))
            self.lots = [N.Tracker(type_name="Splash") for _ in range(2 * len(lots))]
            self.made = key, bakes.OfSea(wide, np.concatenate(waves).astype(np.float32), tuple(lots), (*self.middle, *self.drift, *self.lots), field, self.thin, depth=depth, high=float(top))
        said = [*sea._sets()[0], *sea._sets()[1]]
        for node, v in zip((*self.drift, *self.lots), (*(v * X.time() for v in sea._current), *(v for s in said for v in s)), strict=True):
            node.value = v, 0.0
        return self.made[1]

    def _rim(self) -> tuple:
        """(half its sides, cell, where its rim begins, where the mesh does), the last two in cells from its sides."""
        (nx, ny), cell = (a.count for a in self.made[1].top.axes), self.made[1].top.axes[0].step
        ends = RING + math.ceil(max(EASE * min(nx, ny), 6.0) / 2)
        return .5 * nx * cell, .5 * ny * cell, cell, min(RING + 1.0, ends - 2.0), float(ends)

    def over(self, p, cell) -> list:
        """The place `p` of the sheet, whose points stand `cell` apart there: over the rim it goes over to how high the water was worked out to stand; under the
        mesh it goes on a little, and is then below all of it."""
        hx, hy, own, begins, ends = self._rim()
        x, y, z = p
        cx, cy = (m.read("value", 0) for m in self.middle)
        far = X.minimum(hx - X.abs(x - cx), hy - X.abs(y - cy)) / own  # inwards from its sides
        s = X.minimum(X.maximum((far - begins) / (ends - begins), 0.0), 1.0)
        s = s * s * (3.0 - 2.0 * s)
        inner = far - ends
        stands = self.made[1].top.column("top").at(x, y, component=0) - .3 * own * X.maximum(inner - 3.0, 0.0)
        gone = -(self.made[1].wide[2] + 4 * own)
        return [x, y, X.where(X.logical_and(far > begins, self.there.read("value", 0) > .5), X.where(inner > 4.0 + 1.5 * cell / own, gone, z + (stands - z) * s), z)]

    def settled(self, node) -> None:
        """Says where it goes and when it is seen, when the whole tree stands; `node`: the liquid's."""
        there = 1.0
        for n in _above(node):
            if n.clips("opacity") or n.base("opacity") != 1:
                raise NotImplementedError("P.Liquid(sea): it is a part of the sea, whose sheet is open where it lies, and doesn't fade by itself yet. "
                                          "Add it or take it away at once, or give the sea another look")
            there = there * n.read("visible")
        self.there.value = there, 0.0
        x, y = self._middle()
        for node, v in zip(self.middle, (x, y), strict=True):
            node.value = v, 0.0

    def _middle(self) -> tuple:
        thing = self._about()
        if thing is None or self.around is not None and thing is not self.around:
            return tuple(self.around)[:2]
        node = max(riding._parts(thing), key=riding._across)
        if _loose(node.node):  # where it goes follows from this
            (a, b, _), (c, d, _) = riding._extent(node)
            if None in (a, b, c, d):
                raise ValueError("P.Liquid(sea): where what is loose meets the water isn't known, so say about which place the sea is worked out, around=(x, y)")
            return .5 * (a + c), .5 * (b + d)
        box = [node.node.read_box("points", k) for k in (0, 1, 3, 4)]
        return .5 * (box[0] + box[2]), .5 * (box[1] + box[3])

    def taken_away(self) -> None:
        for node in (*self.middle, self.there, *self.drift, *self.lots):
            node.value = 0.0, 0.0


def told(parts: list, story) -> dict:
    """What the sea's materials are given of its parts."""
    boxes, rims, tops = [(0.0,) * 4] * MOST, [(1.0, 0.0, 1.0)] * MOST, [story.once("no splash", _nothing).column("top")] * MOST
    for k, part in enumerate(parts):
        hx, hy, cell, begins, ends = part._rim()
        there = part.there.read("value", 0)
        boxes[k] = (*(m.read("value", 0) for m in part.middle), hx * there, hy * there)
        rims[k], tops[k] = (cell, begins, ends), part.made[1].top.column("top")
    return dict(splashes=len(parts), boxes=boxes, rims=rims, **{f"top{k}": t for k, t in enumerate(tops)})


def _nothing() -> SampledField:
    f = SampledField(Axis(1, 0.0, 1.0), Axis(1, 0.0, 1.0))
    f.constant("top", np.zeros((1, 1, 3), np.float32))
    return f


def of(sea, there) -> list:
    """The liquids among the handles `there` that are parts of `sea`, each with its Part."""
    out = [(h, h.__dict__["_part"]) for h in there if h.__dict__.get("_of_sea") is sea]
    if len(out) > MOST:
        raise NotImplementedError(f"P.Liquid(sea): {len(out)} parts of one sea are worked out, and there may be {MOST}")
    if len({id(p) for _, p in out}) < len(out):
        raise NotImplementedError("P.Liquid(sea): it was copied, and what a part of a sea is about isn't copied with it. Make another, P.Liquid(sea, touches=...)")
    if out and sea._shape_by is not None:
        raise NotImplementedError("P.Liquid(sea): a sea with a form of its own under the waves (shape_by=) is not worked out yet")
    return out


def _above(node):
    while node is not None:
        yield node
        node = node.parent


def _loose(node) -> bool:
    return any(n.__dict__.get("loose") is not None for n in _above(node))


def _turns(thing) -> bool:
    """Whether it turns as the film goes, as far as its nodes say."""
    from palladion.mobject.values import is_expr

    for m in riding._parts(thing):
        for n in _above(m.node):
            names = type(n).property_names().values()
            for name in ("rotation", "angle"):
                if name in names and (n.clips(name) or any(is_expr(v) for v in np.ravel(np.asarray(n.base(name), object)))):
                    return True
    return False


def put(sea, parts: list, looks: list, records: list, clear: bool) -> None:
    """Gives each part's liquid its record and its look; `taken` gives back what it had. What is thin is clear water, unless the sea has a look of its own."""
    sea.__dict__["_splashed"] = [(liquid.node, liquid.node.liquid, liquid.node.shader, (liquid.node.base("base_color"), liquid.node.roughness), part.thin, part.thin.shader, part.thin.clear) for liquid, part in parts]
    for (liquid, part), look, record in zip(parts, looks, records, strict=True):
        if not clear:
            part.thin.shader, part.thin.clear = look, None
        liquid.node.liquid = replace(liquid.node.liquid, sea=record, cell=record.top.axes[0].step)
        liquid.node.shader = look
        liquid.node.base_color = tuple(sea.node.read("base_color", k) for k in range(3))
        liquid.node.roughness = .1  # that and the colour: what is seen of it in clear water and in mirrors


def taken(sea) -> None:
    for node, liquid, shader, plain, thin, its, clear in sea.__dict__.pop("_splashed", ()):
        node.liquid, node.shader, (node.base_color, node.roughness), thin.shader, thin.clear = liquid, shader, plain, its, clear
