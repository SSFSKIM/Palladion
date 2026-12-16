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


def staggered_members(animation) -> list:
    """The members `animation`'s lag walks, as its hand-over kept them: the list each lagged
    form staggers (`_staggered`, set in its `_set_up`; an `.animate` chain's `_order`),
    empty without a lag or where the form staggers nothing (`Rotating`, whose release
    counterpart turns the whole, rotation.py:109-119). The one list both the refusal and the
    warning read."""
    if not getattr(animation, "lag_ratio", 0):
        return []
    got = animation.__dict__.get("_staggered")
    if got is None:
        got = animation.__dict__.get("_order")
    return list(got or ())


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
    none); the glyph-order parity corpus (`tex_glyph_order`) their order for equations, a
    construct it names as differing warned of (`warn_glyph_differences`). A construct in
    neither is admitted on that general evidence: the proof's residual. Asked after the
    form's checks that do not depend on the lag, so the remedy builds."""
    members = staggered_members(animation)
    if not members:
        return
    from palladion.text.text import Text

    what, lag = type(animation).__name__, animation.lag_ratio
    subject = animation.mobjects[0] if getattr(animation, "mobjects", None) else None
    units = _units(members)
    inked = {id(m): _inked(m) for kind, _, m in units if kind == "whole"}
    head = f"{what}(lag_ratio={lag!r}) staggers the drawn members of {subject!r} one after another"
    remedy = "Write it with lag_ratio=0: every member then moves at once, where Manim staggers them"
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
        raise NotImplementedError(
            f"{head}; in Manim {there}; this build would stagger {m!r} as one member, so the members would start "
            f"at other times than Manim's. {remedy}")
    if per_glyph_proved:
        return
    counts: dict = {}
    for kind, owner, _ in units:
        if kind == "glyph":
            counts[id(owner)] = (owner, counts.get(id(owner), (owner, 0))[1] + 1)
    for owner, n in counts.values():
        if n > 1:
            noun = "letters" if isinstance(owner, Text) else "glyphs"
            raise NotImplementedError(
                f"{head}, and {n} {noun} of {owner!r} are among them, as Manim's members are; this build would "
                f"apply {what} to each of them on its own, which is not yet checked against Manim's frames. {remedy}")


class GlyphTimingWarning(UserWarning):
    """A lagged animation over a typeset that holds a construct whose glyphs differ from
    Manim CE 0.20.1's (`glyphs.structure.GLYPH_DIFFERENCES`): its glyphs' timing within the
    animation differs from Manim's, its end frame does not. At the animation's line."""


def warn_glyph_differences(animation) -> None:
    """Warns, once per construct, where the members `animation`'s lag walks
    (`staggered_members`) include glyphs of a construct of `GLYPH_DIFFERENCES` in an
    equation (the table measures TeX's glyphs; a text's letters are Pango's): an equation
    walked whole, or all of whose glyphs with ink are walked, by its whole source (a
    construct such as negative space draws no glyph of its own); some of its glyphs, by
    the construct's span overlapping theirs. The release staggers its own glyphs of that
    construct (animation.py:284, 349-351), not as many, or not in the order, as this
    build's; every member keeps its end."""
    members = staggered_members(animation)
    if not members:
        return
    import warnings

    from palladion.glyphs.structure import GLYPH_DIFFERENCES, differences_in
    from palladion.tex.mathtex import SingleStringMathTex

    walked: dict = {}
    for kind, owner, m in _units(members):
        if kind != "other" and isinstance(owner, SingleStringMathTex):
            walked.setdefault(id(owner), (owner, []))[1].append(None if kind == "whole" else m)
    found: dict = {}
    for eq, glyphs in walked.values():
        source = eq._typeset_source()
        whole = None in glyphs or len(glyphs) >= _inked_declared(eq)
        for construct, (a, b) in differences_in(source):
            if whole or any(g.item.source is None or (g.item.source[0] < b and a < g.item.source[1]) for g in glyphs):
                found.setdefault(construct, eq)
    what = type(animation).__name__
    what = ".animate" if what == "AnimationBuilder" else what  # as the author wrote the chain
    file, line = getattr(animation, "site", None) or ("<unknown>", 0)
    told = animation.__dict__.setdefault("_glyphs_warned", set())  # once, however often it is prepared
    for construct, eq in found.items():
        if construct in told:
            continue
        told.add(construct)
        d = GLYPH_DIFFERENCES[construct]
        warnings.warn_explicit(GlyphTimingWarning(
            f"{what}(lag_ratio={animation.lag_ratio!r}) staggers the glyphs of {eq!r}, which holds {construct}: "
            f"{d.what} (a named difference from Manim CE 0.20.1's glyphs, GLYPH_DIFFERENCES[{construct!r}]), so the "
            f"timing of the glyphs within the animation differs from Manim's; its end frame is the same"),
            GlyphTimingWarning, file, line)


def _inked_declared(eq) -> int:
    """How many glyphs with ink a declared typeset has."""
    return sum(1 for g in eq._glyphs or () if g.item.ink is not None)


__all__ = ["GlyphTimingWarning", "declared", "drawn_members", "paint_nodes", "refuse_lagged_glyphs", "refuse_typeset_items",
           "staggered_members", "warn_glyph_differences"]
