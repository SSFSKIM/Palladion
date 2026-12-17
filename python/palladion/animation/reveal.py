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


def staggered_members(animation) -> list | None:
    """The members `animation`'s lag walks, as its hand-over kept them: the list each lagged
    form staggers (`_staggered`, set in its `_set_up`; an `.animate` chain's `_order`); empty
    without a lag, or for a form whose release counterpart staggers nothing
    (`_staggers_nothing`, which names the release's line); None for a lagged form that
    records neither, which `refuse_unrecorded_lag` refuses where that could hide a
    typeset walked as one member. The one list the refusals read."""
    if not getattr(animation, "lag_ratio", 0) or getattr(type(animation), "_staggers_nothing", None):
        return []
    for name in ("_staggered", "_order"):
        if name in animation.__dict__:
            return list(animation.__dict__[name] or ())
    return None


def _units(members) -> list:
    """Each staggered member as `(kind, owner, member)`: "whole" for a text or an equation
    walked as one member (its glyphs not declared; the owner itself), "glyph" for a glyph
    (its owner the text or equation it belongs to), "other" for anything else."""
    from palladion.glyphs.parts import TypesetGlyph
    from palladion.glyphs.typeset import GlyphTypeset

    out = []
    for m in members:
        if isinstance(m, TypesetGlyph):
            out.append(("glyph", m._equation, m))
        elif isinstance(m, GlyphTypeset) and not m.glyphs_declared:
            out.append(("whole", m, m))
        else:
            out.append(("other", None, m))
    return out


def _inked(typeset) -> int:
    """How many of an undeclared typeset's own items have ink: its members in the release."""
    return sum(1 for it in typeset._ask_structure().items if it.ink is not None)


_REMEDY = ("Set lag_ratio=0 on it: every member then animates at once, with no stagger, where Manim staggers them one "
           "letter or glyph at a time")


def _head(animation) -> str:
    subject = animation.mobjects[0] if getattr(animation, "mobjects", None) else None
    return (f"{type(animation).__name__}(lag_ratio={animation.lag_ratio!r}) staggers the drawn members of {subject!r} "
            "one after another")


def _refuse_whole(animation, members, unrecorded: str | None) -> None:
    """Refuses where a typeset walked as one member among `members` is not one member in the
    release: its glyphs with ink several, or none while another member draws."""
    from palladion.text.text import Text

    units = _units(members)
    inked = {id(m): _inked(m) for kind, _, m in units if kind == "whole"}
    for kind, _, m in units:
        if kind != "whole" or inked[id(m)] == 1:
            continue
        n = inked[id(m)]
        if n == 0:
            if not any(k != "whole" or inked[id(x)] for k, _, x in units if x is not m):
                continue
            there = f"{m!r}, which draws no glyph, has no points and takes no place in the lag"
        else:
            noun = "letters" if isinstance(m, Text) else "glyphs"
            there = f"each of the {n} {noun} of {m!r} is a member, and {m!r}, with no points of its own there, is none"
        here = (f"this build does not record which members {type(animation).__name__}'s lag walks, and may stagger "
                f"{m!r} as one member" if unrecorded else f"this build would stagger {m!r} as one member")
        raise NotImplementedError(
            f"{_head(animation)}; in Manim {there}; {here}, so the members would start at other times than "
            f"Manim's. {_REMEDY}")


def refuse_lagged_glyphs(animation, *, per_glyph_proved: bool = True) -> None:
    """Refuses `animation`'s lag where the members it staggers (`staggered_members`) are not
    the release's. The release's lag runs over `family_members_with_points()`
    (`Animation.get_all_families_zipped`, animation.py:284; `Transform`'s, transform.py:239;
    `interpolate_mobject`, animation.py:349-351), where a `Text` or `MathTex` has no points of
    its own: its glyph paths are its members (an equation's in its parts), a space none. Here
    a typeset whose glyphs are not declared is one member: refused where its glyphs with ink
    are several, or none while another staggered member draws (it would shift that one's
    place); members that draw nothing on both sides change nothing drawn. Only its own
    glyphs count: a member added to it is a member of the family here as there.
    `per_glyph_proved=False` (a warp): several glyphs of one typeset among the members are
    refused, each glyph warped on its own being unchecked against the release.

    Admitted: a typeset walked by its glyphs (declared). The golden `v5_lagged_typeset_fades`
    holds their count, order and alpha at every frame to the release's (the owner's S10 group
    14 members, 13 without its arrow, a text and an equation 6, `Text("a b  c")` 3: a space
    none); the glyph-order parity corpus (`tex_glyph_order`) their order for equations, where
    `glyphs.structure.GLYPH_DIFFERENCES` names the constructs whose glyphs differ (their
    timing within a lag differs; the end frame does not). A construct in neither is admitted
    on that general evidence: the proof's residual. Asked after the form's checks that do
    not depend on the lag, so the remedy builds."""
    members = staggered_members(animation)
    if not members:
        return
    _refuse_whole(animation, members, None)
    if per_glyph_proved:
        return
    from palladion.text.text import Text

    counts: dict = {}
    for kind, owner, _ in _units(members):
        if kind == "glyph":
            counts[id(owner)] = (owner, counts.get(id(owner), (owner, 0))[1] + 1)
    for owner, n in counts.values():
        if n > 1:
            noun = "letters" if isinstance(owner, Text) else "glyphs"
            what = type(animation).__name__
            raise NotImplementedError(
                f"{_head(animation)}, and {n} {noun} of {owner!r} are among them, as Manim's members are; this build "
                f"would apply {what} to each of them on its own, which is not yet checked against Manim's frames. "
                f"{_REMEDY}")


def refuse_unrecorded_lag(animation) -> None:
    """Fails closed: a lagged form that records no list of the members its lag walks
    (`staggered_members` None) is refused where its subjects' family, as the release walks
    it (`family_members_with_points`, mobject.py:2492), holds a typeset whose glyphs are not
    declared and are not one member there, since nothing shows this build walks the
    release's members. A form proved to stagger nothing names the release's line in
    `_staggers_nothing`. A group's lag (`AnimationGroup`, and so `Succession`, `LaggedStart`,
    `Blink`, `Broadcast`) times its animations, not its subjects' members (the release's
    `build_animations_with_timings`, composition.py:146-160: each animation starts after the
    run times before it times `lag_ratio`; `interpolate`, :162, interpolates each animation
    whole): each of its animations answers for its own lag at its own hand-over. Asked at
    the hand-over, after `_set_up` (a reveal's glyphs are declared by then)."""
    from palladion.timeline.composition import AnimationGroup

    if isinstance(animation, AnimationGroup) or staggered_members(animation) is not None:
        return
    members = [m for x in getattr(animation, "mobjects", ()) if hasattr(x, "family_members_with_points")
               for m in x.family_members_with_points()]
    _refuse_whole(animation, members, "unrecorded")


__all__ = ["declared", "drawn_members", "paint_nodes", "refuse_lagged_glyphs", "refuse_typeset_items",
           "refuse_unrecorded_lag", "staggered_members"]
