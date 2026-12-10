"""How a drawn member is revealed (C3 V5; AD8): the questions a reveal asks its subject.

`Create` and its kin show, of each drawn member, the part between two proportions of it
that are functions of progress, as the member answers `_reveal(start, end)` (the
kernel's question: a path answers with its trim, Manim's proportion of curves; a plot
with its parameter range, V7; any other handle refuses). Here: which members are drawn,
and which subjects refuse to be taken member by member.
"""

from __future__ import annotations

from palladion.ir import schema_fb as fb


def drawn_members(subject, *, inverted: bool = False) -> list:
    """The members of `subject` a reveal draws, one by one: its family members with
    points, in Manim's order (`family_members_with_points`), or, `inverted`, in the order
    Manim's `invert(recursive=True)` leaves the family (each member's members reversed,
    itself before them). Every walk of drawn members of the reveals comes here, so what
    a typeset subject must declare first is asked in one place (`declared`): an
    equation's or a text's glyphs, which are its drawn members as Manim's glyph paths
    are, the typeset node itself drawing nothing once they are declared."""
    declared(subject)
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


def declared(subject) -> None:
    """Declares, before a walk of `subject`'s family, every member that declares its
    members on demand (the kernel's `_resolve_for_view`: an equation or a text its
    glyphs, a part or selection of one the glyphs it selects), down the family as each
    declaration makes it. Declaring is not an edit of the picture; at the hand-over, where
    the reveals ask, the tree has settled."""
    from palladion.mobject.animate import _declares_on_demand

    seen, stack = set(), [subject]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        if _declares_on_demand(m):
            m._resolve_for_view()
        stack.extend(m._submobjects)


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


__all__ = ["declared", "drawn_members", "refuse_typeset_items"]
