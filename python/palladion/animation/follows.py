"""What a line after a play gives an object to go by from then on: `x.move_to(dot.live)`, `x.always.next_to(y)`,
`x.set_color(value)`. Before the first play such an edit is the object's own binding; here it is the binding from
its moment (`timeline.mapped.Bindings`), worked out on a copy of the object as it stands at the line."""

from __future__ import annotations

from dataclasses import dataclass

from palladion.timeline.animation import Change

from ._base import ManimAnimation


@dataclass(frozen=True)
class From:
    """`by` more than the component is at that moment."""

    by: object


_PAINT = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"))  # a text's is its letters'


class Follows(ManimAnimation):
    """`mobject`'s properties go by `sets`, `(object, its node, property, components)` each, from
    the moment it is played; `now` is the copy that was edited, `pairs` each object of the family with its own."""

    def __init__(self, mobject, sets, now, pairs, method: str):
        super().__init__(mobject, run_time=0.0, suspend_mobject_updating=False)
        self._sets, self.target_mobject, self._comes_out_as, self._method = sets, now, pairs, method

    _unplaced = ()  # the axes on which it goes by where it stands, which the script does not know

    def _plan(self, compiler):
        self._sets_of = []
        for h, node, prop, value in self._sets:
            letters = [g.node for g in vars(h).get("_glyphs") or ()] if node is h.node and prop in _PAINT else ()
            for n in letters or (node,):
                self._sets_of.append((n, prop, _from(value)))
                compiler.bindings.say(self, n, prop, [v.by if isinstance(v, From) else v for v in value])

    def changes(self) -> list:
        return [Change(node, prop, fn) for node, prop, fn in self._sets_of]


def _from(value):
    return lambda p, cur: tuple(c + v.by if isinstance(v, From) else v for v, c in zip(value, cur))


__all__ = ["Follows"]
