"""An author's word for a place in the drawing order beside a named object, `x.set_order(in_front_of=y)` (rule 5 of the core's
design page, 2026-12-23).

Said before the film, the nodes of what is ordered hold it; at a moment of the film, the item of that line says it
(`Item._said`). Which nodes lie beside which, and until when, the compile works out (`timeline/named_order.py`)."""

from __future__ import annotations

from dataclasses import dataclass, replace

from .making_order import SEQ

HELD = "_beside_said"  # the attribute of a node that holds it
SAID = [False]  # whether this process has said one: a compile without any looks for none


@dataclass(frozen=True, eq=False)
class Beside:
    by: object  # the object it is ordered by
    behind: bool
    site: tuple  # the author's line
    turn: int  # when the script said it (`making_order`)

    @classmethod
    def of(cls, named, behind: bool) -> Beside:
        from palladion.core import Tracker
        from palladion.expr import call_site

        from .handle import Mobject, is_view
        from .style import refuse_solids

        word = "behind" if behind else "in_front_of"
        if isinstance(named, Mobject) and is_view(named):
            named = named._real
        if not isinstance(named, Mobject):
            raise TypeError(f"set_order({word}=...) names the object it is to lie beside, not {named!r}")
        if isinstance(named.node, Tracker):
            raise TypeError(f"set_order({word}=...) names an object that is drawn, and {named!r} is a value")
        refuse_solids(named, f"set_order({word}=...)")
        SAID[0] = True
        members_of(named)
        vars(named)["_names_an_order"] = True  # its members at this line count, whatever a later one makes of them (`regroup`)
        return cls(named, behind, call_site(), next(SEQ))

    def written(self, x: str = "x", y: str = "y") -> str:
        return f"`{x}.set_order({'behind' if self.behind else 'in_front_of'}={y})`"

    def in_copy(self, memo: dict) -> Beside:
        """What a copy says, which is ordered by the copy of what was copied with it."""
        from .collection import projection
        from .style import drawn

        if (new := memo.get(id(self.by))) is None and self.by.node is None and (parts := drawn(self.by)) and all(
                id(m) in memo for m in parts):  # all that a group of the author's holds
            new = projection(self.by, [memo[id(m)] for m in parts])
        return self if new is None else replace(self, by=new)


def members_of(named) -> list:
    """The members a group of the author's has now, a selection's found if they were not yet, those of what is drawn as
    one its own."""
    its = [] if named.node is not None and named._owns_members() else list(named._submobjects)
    for m in its:
        members_of(m)
    return its


def said(node) -> Beside | None:
    """What was said of `node` before the film."""
    return vars(node).get(HELD)
