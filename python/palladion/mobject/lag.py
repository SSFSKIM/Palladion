"""What an animation's `lag_ratio` goes over: the members it starts one after another.

- One `Text`, `MathTex` or number given by itself (`FadeIn(text, lag_ratio=.3)`): its
  letters, in the order they are read. A lag on one text can mean nothing else.
- A collection: its drawn members in Manim's order, a text, an equation or a layer in it one
  member whole, whether or not another animation has drawn it by its letters. (Manim, whose
  letters are members like any other, counts every letter of every text there.)

The reveals (`Create`, `Write` and their kin) and the morphs, which draw letter by letter in
Manim's order whatever the lag, count letters in a collection too: they ask
`family_members_with_points`, not this.
"""

from __future__ import annotations


def is_typeset(handle) -> bool:
    """Whether `handle` is one typeset object (a text, an equation, a number), whose drawn
    members are its letters."""
    from palladion.glyphs.typeset import GlyphTypeset

    return isinstance(handle, GlyphTypeset)


def lag_units(subject) -> list:
    """The members a lag over `subject` starts one after another (the module's docstring).
    One typeset object declares its letters for it."""
    from .layer import Layer

    if is_typeset(subject):
        subject._resolve_for_view()
        return subject.family_members_with_points()
    whole = {}  # id of a member drawn in a typeset object or a layer -> that object
    for m in subject.get_family():  # an owner before what it holds
        if id(m) not in whole and (is_typeset(m) or m is not subject and isinstance(m, Layer)):
            whole.update((id(k), m) for k in m.get_family())
    return list({id(u): u for u in (whole.get(id(m), m) for m in subject.family_members_with_points())}.values())


def lag_index(units: list) -> dict:
    """`id(handle)` to its place among `units`, a typeset object's letters and what a group holds at its own."""
    out = {}
    for i, u in enumerate(units):
        for m in u.get_family() if is_typeset(u) or u.node is None else (u,):
            out.setdefault(id(m), i)
    return out


def lagged(subject, members: list, lag) -> list[tuple]:
    """`(member, index, count)` of each of `members`, drawn members of `subject`, for
    `Animation.alpha`: its place in the lag, or all alike without one."""
    if not lag:
        return [(m, 0, 1) for m in members]
    units = lag_units(subject)
    index = lag_index(units)
    return [(m, index[id(m)], len(units)) for m in members]


__all__ = ["is_typeset", "lag_index", "lag_units", "lagged"]
