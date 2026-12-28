"""What a line after a play gives an object to go by from then on: `x.move_to(dot.live)`, `x.always.next_to(y)`,
`x.set_color(value)`. Before the first play such an edit is the object's own binding; here it is the binding from
its moment (`timeline.mapped.Bindings`), worked out on a copy of the object as it stands at the line."""

from __future__ import annotations

from dataclasses import dataclass
from types import SimpleNamespace

import numpy as np

from palladion.core.properties import LINEAR, PLACING
from palladion.mobject.frame import add, affine_vector, carried, inverse, linear_of, matmul3
from palladion.timeline.animation import Change

from ._base import ManimAnimation


@dataclass(frozen=True)
class From:
    """`by` more than the component is at that moment."""

    by: object


_PAINT = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"))  # a text's is its letters'


class Follows(ManimAnimation):
    """`mobject`'s properties go by `sets`, `(object, its node, property, components, had)` each, from
    the moment it is played; `now` is the copy that was edited, `pairs` each object of the family with its own.
    `had`: the place, turn and size that copy had."""

    def __init__(self, mobject, sets, now, pairs, method: str):
        super().__init__(mobject, run_time=0.0, suspend_mobject_updating=False)
        self._sets, self.target_mobject, self._comes_out_as, self._method = sets, now, pairs, method
        self._notes: dict = {}  # id of a node -> what `mobject.together.follows` noted of what it draws

    _figures = ()  # those of the family that are placed whole, and draw what their own values say
    _unplaced = ()  # the axes on which it goes by where it stands, which the script does not know
    _held: dict = {}  # by a node's id how a hand has it or has put it, `(R, p)`: what the copy goes by is of the scene, and it goes in that
    _over_others = frozenset()  # the ids of nodes whose copies stand over other points: they lay in a layer when copied

    def _plan(self, compiler):
        self._sets_of = []
        redrawn = {}
        for h, node, prop, value, had in self._sets:
            if prop in PLACING and (id(node) in self._held or id(node) in self._over_others or compiler.shapes.changed(node, self)):
                self._say(compiler, compiler.carriers.leads(node, self), prop, value)
                redrawn.setdefault(id(node), (node, dict(had), had))[1][prop] = value
                continue
            letters = [g.node for g in vars(h).get("_glyphs") or ()] if node is h.node and prop in _PAINT else ()
            self._say(compiler, letters or (node, *(compiler.carriers.leads(node, self) if prop in PLACING else ())), prop, value)
        for node, value, had in redrawn.values():
            goes = self._carried(compiler, node, value, had)
            whole = [v for p in LINEAR for v in value[p]]
            for prop, fn in goes.items():
                self._sets_of.append((node, prop, fn))
                by = whole if len(goes) == len(PLACING) and prop in LINEAR else value[prop]  # each part reads the whole map
                compiler.bindings.say(self, node, prop, [v.by if isinstance(v, From) else v for v in by])

    def _say(self, compiler, nodes, prop: str, value) -> None:
        for n in nodes:
            self._sets_of.append((n, prop, _from(value)))
            compiler.bindings.say(self, n, prop, [v.by if isinstance(v, From) else v for v in value])

    def _carried(self, compiler, node, value: dict, had: dict) -> dict:
        """What `node`, which draws another shape than it was made with, goes by where the copy that was edited, made of
        that shape, goes by `value` instead of `had`: each moved by the same map of the scene. (What followed something
        before goes on with it in both, `cur` and `had`, so it is gone from what they are apart.)"""
        from palladion.expr import cos, sin

        k = tuple(v / w for v, w in zip(value["scale"], had["scale"]))
        out, turned, sized = {}, not _one(value["angle"], had["angle"]), not _one(k, (1.0, 1.0, 1.0))
        a = value["angle"][0] - had["angle"][0] if turned else 0.0
        R, by = self._held.get(id(node), (None, None))
        if not all(_one(value[p], had[p]) for p in ("rotation", "skew")) or sized and not _one(k[:1], k[1:2]):
            A = self._map(compiler, node, value, had)
            within = A if R is None else matmul3(matmul3(R.T, A), R)
            out = {p: self._under(node, p, within, a) for p in LINEAR}
        else:
            c, s = (cos(a), sin(a)) if turned else (1.0, 0.0)
            A = ((k[0] * c, -k[1] * s, 0.0), (k[0] * s, k[1] * c, 0.0), (0.0, 0.0, k[2]))
            if turned:
                out["angle"] = lambda p, cur: (cur[0] + a,)
            if sized:
                out["scale"] = lambda p, cur: tuple(c * x for c, x in zip(cur, k))

        def place(p, cur):
            if R is not None:
                there = [add(x, d) for x, d in zip(affine_vector(R, list(cur), (0.0, 0.0, 0.0)), by)]
                goes = [v.by + x if isinstance(v, From) else add(v, y) for v, x, y in zip(value["translation"], there, affine_vector(
                    np.array(A, dtype=object), [x - w for x, w in zip(there, had["translation"])], (0.0, 0.0, 0.0)))]
                return tuple(affine_vector(R.T, [x - d for x, d in zip(goes, by)], (0.0, 0.0, 0.0)))
            if any(isinstance(v, From) for v in value["translation"]):
                return tuple(c + v.by if isinstance(v, From) else v + c - w
                             for v, c, w in zip(value["translation"], cur, had["translation"]))
            return tuple(add(x, y) for x, y in zip(affine_vector(
                np.array(A, dtype=object), [c - w for c, w in zip(cur, had["translation"])], (0.0, 0.0, 0.0)),
                value["translation"], strict=True))

        out["translation"] = place
        return out

    def _map(self, compiler, node, value: dict, had: dict) -> np.ndarray:
        """The map of the scene that takes an object with `had`'s turn, lean and size to `value`'s."""
        from palladion.timeline.compile import resumes_binding

        if any(resumes_binding(node, p) for p in LINEAR):
            raise NotImplementedError(
                f"{self._method}(...) stretches {self.mobject!r} or turns it out of its plane by a value from this line on, "
                "and it has taken another shape in a play before and turns or sizes by another value: have it follow this "
                "one before the change of shape too, or write ReplacementTransform(x, y) for the change, and give y both")
        now, was = (linear_of(SimpleNamespace(current=lambda name, v=v: v[name] if name != "angle" else v[name][0]))
                    for v in (value, had))
        return matmul3(now, inverse(was))

    @staticmethod
    def _under(node, prop: str, A, turn):
        """What `node`'s `prop` becomes under the map `A`, from how it stands at that moment."""
        def fn(p, cur):
            held = {name: tuple(node.read(name, i, captured=True) for i in range(getattr(type(node), name).components))
                    if name != prop else tuple(cur) for name in LINEAR}
            parts = dict(zip(LINEAR, carried(held["rotation"], held["angle"][0], held["skew"], held["scale"], A, turn=turn),
                             strict=True))
            return (parts["angle"],) if prop == "angle" else tuple(parts[prop])

        return fn

    def changes(self) -> list:
        return [Change(node, prop, fn) for node, prop, fn in self._sets_of]


def _one(a, b) -> bool:
    """Whether two values are one, whatever the film gives what they read."""
    from palladion.timeline.mapped import _apart, _numbers, _Some

    return not any(_apart(_numbers(a, some.leaf), _numbers(b, some.leaf)).any() for some in (_Some(1), _Some(2)))


def _from(value):
    return lambda p, cur: tuple(c + v.by if isinstance(v, From) else v for v, c in zip(value, cur))


__all__ = ["Follows"]
