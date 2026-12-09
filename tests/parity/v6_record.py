"""What V6's goldens of matrices, tables and brace labels record of a shape (C3 V6 M3;
contract Z5): `v4_record`'s record, and what is attached to a typeset label. Shared by
the generators (`generators/_v6.py`, on Manim) and the test
(`palladion/tex/tests/golden_boxes.py`, on Palladion's handles); numpy only.

`v4_record` records a typeset label by its box and paint and leaves out everything under
it, since a label's own members are glyph outlines, the typesetting's. A mobject attached
to a label (Manim's `add_background_rectangle` on an entry puts the rectangle into the
entry's submobjects) is the shape's, not the typesetting's: after a label's entry comes
one `{"class": "attached", "before_ink": bool, "members": record}` per attached member,
in the label's order. `before_ink` is its place in the draw order against the label's
own ink, which both Manim and the engine paint as a tree, a mobject before its members:
when the ink is the label's own (its node draws it), every attachment is painted over
it; when the ink is in members (glyphs, a stand-in's ink child), an attachment before
the first of them is painted under it, as `add_to_back` puts it.
"""

from __future__ import annotations


def record(mob, rec, is_group, is_label, attached) -> list:
    """`rec` is the `v4_record` module; `attached(label)` gives `(member, before_ink)` for
    each mobject attached to a typeset label, in its order."""
    out = []
    for m in rec.family(mob, is_label):
        out.append(rec.member(m, is_group, is_label))
        if is_label(m):
            out.extend({"class": "attached", "before_ink": bool(before),
                        "members": record(a, rec, is_group, is_label, attached)} for a, before in attached(m))
    return out


def split(members: list, own, own_ink: bool) -> list:
    """`(member, before_ink)` for each of `members` that is not `own(member)`: never before
    the ink when the label draws its own (`own_ink`), else before the first own member."""
    first_own = 0 if own_ink else next((i for i, s in enumerate(members) if own(s)), len(members))
    return [(s, i < first_own) for i, s in enumerate(members) if not own(s)]
