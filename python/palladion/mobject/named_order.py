"""An author's word for a place in the drawing order beside a named object, `x.set_order(in_front_of=y)` (rule 5 of the core's
design page, 2026-12-23).

Said before the film, the nodes of what is ordered hold it; at a moment of the film, the item of that line says it
(`Item._said`). Which nodes lie beside which, and until when, the compile works out (`timeline/named_order.py`)."""

from __future__ import annotations

from dataclasses import dataclass, replace

from palladion.ir.diagnostics import DiagnosticError

from .making_order import SEQ

HELD = "_beside_said"  # the attribute of a node that holds it
SAID = [False]  # whether this process has said one: a compile without any looks for none


@dataclass(frozen=True, eq=False)
class Beside:
    by: object  # the object it is ordered by
    its: tuple  # it, or of a group of the author's all it held at that line, object by object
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
        return cls(named, tuple(objects_in(named)), behind, call_site(), next(SEQ))

    def written(self, x: str = "x", y: str = "y") -> str:
        return f"`{x}.set_order({'behind' if self.behind else 'in_front_of'}={y})`"

    def in_copy(self, memo: dict) -> Beside:
        """What a copy says, which is ordered by the copy of what was copied with it."""
        from .plain_reads import HOOK

        def copied(h):
            if id(h) in memo or HOOK[0] is None:
                return memo.get(id(h))
            facts = HOOK[0].facts
            try:
                return memo.get(id(facts.members.name(h, facts)))  # what took its place in the film
            except DiagnosticError:  # several did, all at once
                return None

        its = [copied(m) for m in self.its]
        return self if not its or None in its else replace(self, by=copied(self.by) or its[0], its=tuple(its))


def objects_in(named) -> list:
    """`named`, or of a group that draws nothing itself all that it holds; what a selection takes is found."""
    return [named] if named.node is not None else [x for m in named._submobjects for x in objects_in(m)]


def said(node) -> Beside | None:
    """What was said of `node` before the film."""
    return vars(node).get(HELD)
