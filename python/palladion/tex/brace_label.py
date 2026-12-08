"""`BraceLabel` and `BraceText`: a brace under a mobject with a label at its tip (C3 V6 M3).

Ported from `manim/mobject/svg/brace.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file), operation for operation: the brace is V4's `Brace`
(`palladion.geometry`), made as Manim's is, `Brace(obj, brace_direction, buff,
**brace_config)`, and the label (`label_constructor`, `MathTex` for `BraceLabel`, `Text`
for `BraceText`) is put with the brace's `put_at_tip`. A brace label is a collection
(AD2) of the brace and the label, keyed from its key (Z4): `child_key("brace")` and
`child_key("label")`.

Kept as Manim 0.20.1 does it, since a translated scene shows it:
- `shift_brace(obj)` makes a new brace for `obj`, which `brace` then names, and moves
  the label to its tip, but the brace label keeps drawing the old brace: the new one is
  not a member (it is unkeyed, being no piece of the label);
- `change_label(*text)` makes the new label at the constructor's default font size,
  not the one the brace label was made with, unless `font_size=` is given again;
- the style keywords a brace label is made with reach the label only when `text` is a
  list or a tuple (then the label takes them all); otherwise it takes `font_size` alone.

`creation_anim` (Manim's `AnimationGroup(GrowFromCenter(brace), FadeIn(label))`) is not
built yet: it waits for the animation vocabulary (V5); meanwhile animate `brace` and
`label` with the animations that exist.
"""

from __future__ import annotations

from palladion.geometry.brace import Brace
from palladion.text import Text
from palladion.theme.constants import DEFAULT_FONT_SIZE, DOWN

from .mathtex import MathTex
from .matrix import KeyedGroup, keyed


class BraceLabel(KeyedGroup):
    """Manim's `BraceLabel`: `brace` on the `brace_direction` side of `obj`, `label` at its tip."""

    def __init__(self, obj, text, brace_direction=DOWN, label_constructor=MathTex,
                 font_size: float = DEFAULT_FONT_SIZE, buff: float = 0.2, brace_config: dict | None = None, *,
                 key: str | None = None, **kwargs) -> None:
        self.label_constructor = label_constructor
        super().__init__(key=key, **kwargs)
        self.brace_direction = brace_direction
        if brace_config is None:
            brace_config = {}
        self.brace = Brace(obj, brace_direction, buff, **{"key": self.child_key("brace"), **brace_config})
        label_key = keyed(label_constructor, self.child_key("label"))
        if isinstance(text, (tuple, list)):
            self.label = self.label_constructor(*text, font_size=font_size, **{**label_key, **kwargs})
        else:
            self.label = self.label_constructor(str(text), font_size=font_size, **label_key)
        self.brace.put_at_tip(self.label)
        self.add(self.brace, self.label)

    def shift_brace(self, obj, **kwargs):
        """A new `brace` for `obj` (a list is grouped), and the label at its tip; the brace
        drawn stays the old one, as in Manim."""
        if isinstance(obj, list):
            obj = self.get_group_class()(*obj)
        self.brace = Brace(obj, self.brace_direction, **kwargs)
        self.brace.put_at_tip(self.label)
        return self

    def change_label(self, *text, **kwargs):
        """A new label of `text` (the constructor's keywords) in place of the old, at the tip."""
        self.remove(self.label)
        self.label = self.label_constructor(*text, **{**keyed(self.label_constructor, self.child_key("label")),
                                                      **kwargs})
        self.brace.put_at_tip(self.label)
        self.add(self.label)
        return self

    def change_brace_label(self, obj, *text, **kwargs):
        self.shift_brace(obj)
        self.change_label(*text, **kwargs)
        return self


class BraceText(BraceLabel):
    """A `BraceLabel` whose label is `Text`."""

    def __init__(self, obj, text, label_constructor=Text, **kwargs) -> None:
        super().__init__(obj, text, label_constructor=label_constructor, **kwargs)


__all__ = ["BraceLabel", "BraceText"]
