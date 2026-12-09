"""How a drawn member is revealed (C3 V5; AD8): the questions a reveal asks its subject.

`Create` and its kin show, of each drawn member, the part between two proportions of it
that are functions of progress. A handle answers `_reveal(start, end)` with the changes
that show that part; the default answer, here, is the trim range of its path node
(Manim's proportion of curves, `VMobject.pointwise_become_partial`). A plot answers with
its parameter range and no trim (V7).
"""

from __future__ import annotations

from palladion.ir import schema_fb as fb
from palladion.timeline.animation import Change


def drawn_members(subject, *, inverted: bool = False) -> list:
    """The members of `subject` a reveal draws, one by one: its family members with
    points, in Manim's order (`family_members_with_points`), or, `inverted`, in the order
    Manim's `invert(recursive=True)` leaves the family (each member's members reversed,
    itself before them). Every walk of drawn members of the reveals comes here, so what
    a typeset subject must declare first (an equation's glyphs) is asked in one place."""
    if not inverted:
        return subject.family_members_with_points()
    out, stack = [], [subject]
    while stack:  # the family as `get_family` walks it (no member declared), mirrored
        m = stack.pop()
        out.append(m)
        stack.extend(m._submobjects)  # popped last first: the opposite order
    seen, kept = set(), []
    for m in reversed(out):  # Manim's `remove_list_redundancies`: the last occurrence stays
        if id(m) not in seen:
            seen.add(id(m))
            kept.append(m)
    return [m for m in reversed(kept) if m._has_own_points()]


def refuse_typeset_items(subject, what: str) -> None:
    """Refuses, before any member is read, a subject whose members in Manim are typeset
    items it does not hold as members here: a `Text` (Manim's letters) or an equation
    (its glyphs, declared on demand). The handle has no question for "stands for items it
    has not made members"; the narrowest that exist are the kernel's "declares its members
    on demand" (an equation, its parts and selections) and the node's kind (a typeset
    node), and those are asked."""
    from palladion.mobject.animate import _declares_on_demand

    node = subject.node
    if _declares_on_demand(subject) or (node is not None and node.KIND in (fb.NodeKind.Text, fb.NodeKind.Equation)):
        raise NotImplementedError(f"{what} shows the members of {subject!r} one by one, and in Manim those are its "
                                  "letters or glyphs: letters and glyphs as members arrive with the typeset reveals; "
                                  "until then fade it in whole, or put the pieces in a group of their own")


def reveal(member, start, end) -> list[Change]:
    """The changes that show the part `[start(p), end(p)]` of `member`, each a
    proportion in [0, 1] as a function of the animation's linear progress `p`, or None
    where that end stays where it is (0 and 1)."""
    answer = getattr(member, "_reveal", None)
    if answer is not None:
        return answer(start, end)
    node = member.node
    if node is None or not hasattr(type(node), "trim_end"):
        kind = "a collection" if node is None else f"a {node.type_name} node"
        raise NotImplementedError(f"{member!r} cannot be revealed by proportion: it is {kind}, and a visible range "
                                  "(the engine's trim, AD8) is a path's; reveal its paths, or fade it in")
    out = []
    if start is not None:
        out.append(Change(node, "trim_start", lambda p, cur: (start(p),)))
    if end is not None:
        out.append(Change(node, "trim_end", lambda p, cur: (end(p),)))
    return out


__all__ = ["reveal", "drawn_members", "refuse_typeset_items"]
