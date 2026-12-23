"""What a line after a play gives an object to go by from then on: `x.move_to(dot.live)`, `x.always.next_to(y)`,
`x.set_color(value)`. Before the first play such an edit is the object's own binding; here it is the binding from
its moment (`timeline.mapped.Bindings`), worked out on a copy of the object as it stands at the line."""

from __future__ import annotations

from palladion.expr import lift
from palladion.timeline.animation import Change

from ._base import ManimAnimation


class Follows(ManimAnimation):
    """`mobject`'s properties go by `sets`, `(object, its node, property, components, those it had)` each, from
    the moment it is played; `now` is the copy that was edited, `pairs` each object of the family with its own."""

    def __init__(self, mobject, sets, now, pairs, method: str):
        super().__init__(mobject, run_time=0.0, suspend_mobject_updating=False)
        self._sets, self.target_mobject, self._comes_out_as, self._method = sets, now, pairs, method

    def _plan(self, compiler):
        """Whom the sets fall to: what draws the object now, which after a morph is not its own node."""
        self._drawn = said = []
        for h, node, prop, value, had in self._sets:
            drawn = [m.node for m in compiler.lens.at(self, h).members if m.node is not None]
            if any(n is h.node for n in drawn):
                said.append((node, prop, lambda p, cur, v=value: v, value))
            elif node is h.node and prop == "translation":
                by = tuple(lift(v) - w for v, w in zip(value, had))
                said += [(n, prop, lambda p, cur, by=by: tuple(c + d for c, d in zip(cur, by)), by) for n in drawn]
            else:
                raise NotImplementedError(
                    f"{self._method}(...) gives {h!r}'s {prop} a value to go by from this line on, and what draws "
                    "it now is a morph's shape, which only its place can be given to. Write "
                    f"ReplacementTransform(x, y) for that morph, and give y the {prop}")
        for node, prop, _, value in said:
            compiler.bindings.say(self, node, prop, value)

    def changes(self) -> list:
        return [Change(node, prop, fn) for node, prop, fn, _ in self._drawn]


__all__ = ["Follows"]
