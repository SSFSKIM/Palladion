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
    itself before them). An equation's or a text's glyphs are its drawn members, as
    Manim's glyph paths are, the typeset node itself drawing nothing once they are
    declared: a reveal names its subject in `_members_needed`, and the hand-over declares
    it before any item prepares (`Item._members_needed`), so this walk declares nothing.
    Read outside a hand-over (`Write`'s count of its members at the author's line), the
    caller declares first (`declared`)."""
    if not inverted:
        return subject.family_members_with_points()
    return [m for m in _inverted_family(subject) if m._has_own_points()]


def _inverted_family(subject) -> list:
    """The family Manim's `invert(recursive=True)` leaves, on copies of the members'
    lists: each member's list reversed once per visit, its members first (a part shared
    by two groups is visited twice, and ends as it began), then the family walked as
    `get_family` walks it, a member reached twice kept where it is reached last
    (`remove_list_redundancies`)."""
    lists: dict = {}

    def members(m) -> list:
        if id(m) not in lists:
            lists[id(m)] = list(m._submobjects)
        return lists[id(m)]

    def invert(m) -> None:
        for x in list(members(m)):
            invert(x)
        members(m).reverse()

    invert(subject)
    out, stack = [], [subject]
    while stack:  # preorder over the inverted lists
        m = stack.pop()
        out.append(m)
        stack.extend(reversed(members(m)))
    seen, kept = set(), []
    for m in reversed(out):  # the last occurrence stays
        if id(m) not in seen:
            seen.add(id(m))
            kept.append(m)
    return kept[::-1]


def declared(subject) -> None:
    """Declares, before a walk of `subject`'s family, every member that declares its
    members on demand (the kernel's `_resolve_for_view`: an equation or a text its
    glyphs, a part or selection of one the glyphs it selects), down the family as each
    declaration makes it. Declaring is not an edit of the picture. At the hand-over the
    kernel declares what the reveals name (`_members_needed`); this is for a count read
    before it."""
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


def paint_nodes(subject) -> list:
    """The nodes that draw `subject`'s paint (each family member with points asks
    `_paint_nodes`), as the family stands: nothing is declared for it. What paints a
    whole member (the count reveals' opacity, `SpiralIn`'s fade) needs no glyph of a
    typeset member; an undeclared one paints on its own node, a declared one on its
    glyphs'. Only a reveal's per-glyph progress or `Write`'s count asks for glyphs
    (`drawn_members`)."""
    return [n for m in subject.family_members_with_points() for n in m._paint_nodes()]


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


def refuse_lagged_glyphs(subject, lag_ratio, what: str) -> None:
    """Refuses a lag over `subject`'s drawn members where its family holds a text or an
    equation of more than one glyph with ink whose glyphs are not declared: walked as one
    member here, where Manim CE 0.20.1 staggers its letters or glyphs. The release's lag
    runs over `family_members_with_points()` (`Animation.get_all_families_zipped`,
    animation.py:284; `Transform`'s, transform.py:239; `interpolate_mobject`,
    animation.py:349-351), and a `Text` or `MathTex` has no points of its own there: its
    glyph paths are its members (an equation's in its parts). A typeset of one glyph
    with ink is one member on both sides, and a declared one is walked by its glyphs, so
    neither is refused. Asked at the hand-over, after it declares what the timeline
    names (`Item._members_needed`)."""
    if not lag_ratio:
        return
    from palladion.glyphs.typeset import GlyphTypeset
    from palladion.text.text import Text

    for m in subject.get_family():
        if not isinstance(m, GlyphTypeset) or m.glyphs_declared:
            continue
        n = m._drawn_count()
        if n > 1:
            noun = "letters" if isinstance(m, Text) else "glyphs"
            raise NotImplementedError(
                f"{what}(lag_ratio={lag_ratio!r}) staggers the drawn members of {subject!r} one after another, and "
                f"in Manim those include each of the {n} {noun} of {m!r}, which has no points of its own there; this "
                f"build would stagger {m!r} as one member, so it and every member after it would start at another "
                f"time than Manim's. Write it with lag_ratio=0: every member then moves at once, where Manim "
                f"staggers them")


__all__ = ["declared", "drawn_members", "paint_nodes", "refuse_lagged_glyphs", "refuse_typeset_items"]
