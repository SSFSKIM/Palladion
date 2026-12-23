"""`BraceLabel` and `BraceText`: a brace under a mobject with a label at its tip (C3 V6 M3).

Ported from `manim/mobject/svg/brace.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file), operation for operation: the brace is V4's `Brace`
(`palladion.geometry`), made as Manim's is, `Brace(obj, brace_direction, buff,
**brace_config)`, and the label (`label_constructor`, `MathTex` for `BraceLabel`, `Text`
for `BraceText`) is put with the brace's `put_at_tip`. A brace label is a collection
(AD2) of the brace and the label, keyed from its key (Z4): `child_key("brace")` and
`child_key("label")`, each later label `"label.<n>"` (the n-th it has had), so a replaced
label can stay on screen beside the new one. Under an owner (Z4), the rule of
`members_frame.py`: a brace label lives in the frame of the innermost owner its brace and
label share, `shift_brace` and `change_label` do Manim's arithmetic in that frame, and
what they make is drawn in it (`add_as_drawn`): the label goes where the unowned brace
label's would, mapped by the owner, and a target given to `shift_brace` is read where it
is drawn.

Differs from Manim 0.20.1, named: after a scaling owner, `change_label` makes the new
label at the default size in the owner's frame, so it is drawn scaled with the brace
label and the buff from the tip scales too. Manim, after `b.scale(2)`, makes it at the
default size and puts it the unscaled buff from the scaled brace's tip: for
`BraceLabel(Square(), "x")` scaled by 2 and lifted to z = 2, `change_label("y")` gives
Manim's label 0.3223 high, centre y -2.0328; here, in `InWorld(b).scale(2)` and lifted,
0.6446 high, centre y -2.4439 (unowned, `b.scale(2)` gives Manim's).

Kept as Manim 0.20.1 does it, since a translated scene shows it:
- `shift_brace(obj)` makes a new brace for `obj`, which `brace` then names, and moves
  the label to its tip, but the brace label keeps drawing the old brace: the new one is
  not a member (it is unkeyed, being no piece of the label);
- `change_label(*text)` makes the new label at the constructor's default font size,
  not the one the brace label was made with, unless `font_size=` is given again;
- the brace takes its style from `brace_config` alone.

A second difference, named: the style keywords a brace label is made with (`color=`) are
the label's, and every later label's. Manim passes them on only where `text` is a list or a
tuple, and drops them without a word where it is a string.

`creation_anim` (Manim's `AnimationGroup(GrowFromCenter(brace), FadeIn(label))`) is not
built yet: it waits for the animation vocabulary (V5); meanwhile animate `brace` and
`label` with the animations that exist.
"""

from __future__ import annotations

import numpy as np

from palladion.geometry.brace import Brace
from palladion.mobject.handle import is_taken
from palladion.mobject.membership import add_as_drawn
from palladion.text import Text
from palladion.theme.constants import DEFAULT_FONT_SIZE, DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, DOWN

from .mathtex import MathTex
from .matrix import KeyedGroup, key_for, refuse_on_view
from .members_frame import MembersFrame

_NEW_LABEL = ("change it before the timeline names the brace label, or make the new label beside it and fade from "
              "the old label to the new one (which is then not the brace label's member)")
_LABEL_MOVES = ("shift it before the timeline names the brace label, or animate the label itself to its new place "
                "(the brace drawn stays, as `shift_brace` leaves it)")


class BraceLabel(KeyedGroup):
    """Manim's `BraceLabel`: `brace` on the `brace_direction` side of `obj`, `label` at its tip.
    `color=` and other style is the label's; the brace's is `brace_config={"color": ...}`."""

    # One object made of pieces (V8's protocol): a layout container refuses it as an item until
    # it has a node of its own, rather than laying its pieces out as separate items.
    ONE_OBJECT = True

    def __init__(self, obj, text, brace_direction=DOWN, label_constructor=MathTex,
                 font_size: float = DEFAULT_FONT_SIZE, buff: float = 0.2, brace_config: dict | None = None, *,
                 key: str | None = None, **kwargs) -> None:
        self.label_constructor = label_constructor
        super().__init__(key=key, **kwargs)
        self.brace_direction = brace_direction
        if brace_config is None:
            brace_config = {}
        self.brace = Brace(obj, brace_direction, buff, **{"key": self.child_key("brace"), **brace_config})
        args = tuple(text) if isinstance(text, (tuple, list)) else (str(text),)
        self._label_style, config = kwargs, {"font_size": font_size, **kwargs}
        label_key = key_for(label_constructor, self.child_key("label"), *args, **config)
        self.label = self.label_constructor(*args, **{**label_key, **config})
        self._labels = 1  # how many labels it has had: a replacement is keyed `label.<n>`
        self.brace.put_at_tip(self.label)
        self.add(self.brace, self.label)

    def _put_at_tip(self, frame: MembersFrame, brace, label) -> None:
        """The brace's `put_at_tip(label)`, with `brace` in `frame`'s coordinates: computed in
        the frame, so under an owner the label goes where it would relative to the brace label."""
        at = brace._beyond([frame.length(label, i) / 2 for i in range(3)], DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)
        if at is not None:
            label.shift(frame.shift_in_scene(at - frame.critical(label, np.zeros(3))))
            return
        frame.next_to(label, brace.get_tip(), np.round(brace.get_direction()), DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)

    def shift_brace(self, obj, **kwargs):
        """A new `brace` for `obj` (a list is grouped), and the label at its tip; the brace
        drawn stays the old one, as in Manim."""
        refuse_on_view(self, "shift_brace", "a brace measured anew (`brace` rebound)", _LABEL_MOVES)
        if isinstance(obj, list):
            obj = self.get_group_class()(*obj)
        frame = MembersFrame(self.submobjects)
        if frame.scene:
            brace = Brace(obj, self.brace_direction, **kwargs)
            brace.put_at_tip(self.label)  # a refused placement keeps the brace it had
            self.brace = brace
            return self
        brace = Brace(frame.copy_in(obj), self.brace_direction, **kwargs)
        self._put_at_tip(frame, brace, self.label)
        self.brace = frame.to_scene(brace)
        return self

    def change_label(self, *text, **kwargs):
        """A new label of `text` (the constructor's keywords) in place of the old, at the tip.
        Refused, before anything is made, when the timeline has taken the old label or a
        part of it: it would leave the screen it is animated on."""
        refuse_on_view(self, "change_label", "a change of members (a new label)", _NEW_LABEL)
        self._keeps_a_taken_label()
        frame = MembersFrame(self.submobjects)
        role, kwargs = f"label.{self._labels + 1}", {**self._label_style, **kwargs}
        label = self.label_constructor(*text, **{**key_for(self.label_constructor, self.child_key(role), *text,
                                                           **kwargs), **kwargs})
        if frame.scene:
            self.brace.put_at_tip(label)
        else:  # the new label is made detached, in the frame's coordinates, then drawn in the frame
            self._put_at_tip(MembersFrame([]), frame.copy_in(self.brace), label)
            frame.to_scene(label)
        add_as_drawn(self, label)  # the old label goes only once the new one is in: a refusal keeps it
        if self.label is not label:
            self.remove(self.label)
        self.label, self._labels = label, self._labels + 1
        return self

    def _keeps_a_taken_label(self) -> None:
        taken = next((h for m in self.label.get_family() for h in (m, *m._taken_with()) if is_taken(h)), None)
        if taken is not None:
            raise ValueError(
                f"{type(self).__name__}.change_label replaces the label, and the timeline has taken {taken!r}: change "
                "the label before the timeline names it, or make a second label (put it at the tip with "
                "brace.put_at_tip) and fade from one to the other")

    def change_brace_label(self, obj, *text, **kwargs):
        refuse_on_view(self, "change_brace_label", "a change of members (a new label)", _NEW_LABEL)
        self._keeps_a_taken_label()  # before the brace moves
        self.shift_brace(obj)
        self.change_label(*text, **kwargs)
        return self


class BraceText(BraceLabel):
    """A `BraceLabel` whose label is `Text`: `BraceText(box, "width", LEFT)`. Manim takes the label's
    constructor in the direction's place; a function or a class given there is that."""

    def __init__(self, obj, text, *args, brace_direction=DOWN, label_constructor=Text, **kwargs) -> None:
        if len(args) > 2:
            raise TypeError("BraceText takes its object, its text, and a direction and a constructor of the label")
        for given in args:
            if callable(given):
                label_constructor = given
            else:
                brace_direction = given
        super().__init__(obj, text, brace_direction, label_constructor, **kwargs)


__all__ = ["BraceLabel", "BraceText"]
