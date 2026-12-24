"""What a line after a play gives an object to go by from then on: `x.move_to(dot.live)`, `x.always.next_to(y)`,
`x.set_color(value)`. Before the first play such an edit is the object's own binding; here it is the binding from
its moment (`timeline.mapped.Bindings`), worked out on a copy of the object as it stands at the line."""

from __future__ import annotations

from dataclasses import dataclass

from palladion.core.properties import PLACING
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

    _unplaced = ()  # the axes on which it goes by where it stands, which the script does not know

    def _plan(self, compiler):
        self._sets_of = []
        redrawn = {}
        for h, node, prop, value, had in self._sets:
            if prop in PLACING and compiler.shapes.changed(node, self):
                redrawn.setdefault(id(node), (node, dict(had), had))[1][prop] = value
                continue
            letters = [g.node for g in vars(h).get("_glyphs") or ()] if node is h.node and prop in _PAINT else ()
            for n in letters or (node,):
                self._sets_of.append((n, prop, _from(value)))
                compiler.bindings.say(self, n, prop, [v.by if isinstance(v, From) else v for v in value])
        for node, value, had in redrawn.values():
            for prop, fn in self._carried(node, value, had).items():
                self._sets_of.append((node, prop, fn))
                compiler.bindings.say(self, node, prop, [v.by if isinstance(v, From) else v for v in value[prop]])

    def _carried(self, node, value: dict, had: dict) -> dict:
        """What `node`, which draws another shape than it was made with, goes by where the copy that was edited, made of
        that shape, goes by `value` instead of `had`: each moved by the same map of the scene. (What followed something
        before goes on with it in both, `cur` and `had`, so it is gone from what they are apart.)"""
        from palladion.expr import cos, sin

        k = tuple(v / w for v, w in zip(value["scale"], had["scale"]))
        out, turned, sized = {}, not _one(value["angle"], had["angle"]), not _one(k, (1.0, 1.0, 1.0))
        if not all(_one(value[p], had[p]) for p in ("rotation", "skew")) or sized and not (
                _one(k[:1], k[1:2]) or _one(had["angle"], (0.0,)) and not turned):
            raise NotImplementedError(
                f"{self._method}(...) turns {self.mobject!r} out of its plane or stretches it by a value from this line on, "
                "and it has taken another shape in a play before: have it follow that before the change of shape, or write "
                "ReplacementTransform(x, y) for the change, and give y the value")
        if turned:
            a = value["angle"][0] - had["angle"][0]
            out["angle"] = lambda p, cur: (cur[0] + a,)
        if sized:
            out["scale"] = lambda p, cur: tuple(c * x for c, x in zip(cur, k))

        def place(p, cur):
            if any(isinstance(v, From) for v in value["translation"]):
                return tuple(c + v.by if isinstance(v, From) else v + c - w
                             for v, c, w in zip(value["translation"], cur, had["translation"]))
            x, y, z = (c - w for c, w in zip(cur, had["translation"]))
            x, y, z = x * k[0], y * k[1], z * k[2]
            if turned:
                x, y = x * cos(a) - y * sin(a), x * sin(a) + y * cos(a)
            return tuple(v + w for v, w in zip(value["translation"], (x, y, z)))

        out["translation"] = place
        return out

    def changes(self) -> list:
        return [Change(node, prop, fn) for node, prop, fn in self._sets_of]


def _one(a, b) -> bool:
    """Whether two values are one, whatever the film gives what they read."""
    from palladion.timeline.mapped import _apart, _numbers, _Some

    return not any(_apart(_numbers(a, some.leaf), _numbers(b, some.leaf)).any() for some in (_Some(1), _Some(2)))


def _from(value):
    return lambda p, cur: tuple(c + v.by if isinstance(v, From) else v for v, c in zip(value, cur))


__all__ = ["Follows"]
