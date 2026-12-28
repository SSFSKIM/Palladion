"""An animation Manim writes as a `Transform` to a target it builds with the subject's
own methods (C3 V5; AD5, AD7).

Manim copies the subject, edits the copy (`target.rotate(...)`, `target.scale(...)`,
`target.set_color(...)`) and interpolates the points and the style from the one to the
other. Here the edits are recorded on the kernel's view of the subject (`mob.animate`,
`mobject/animate.py`): reads are the engine's state when the animation starts, and each
node the edits reach gets clips of its translation, angle, scale and paint from its
value then (AD7), so nothing is copied and a collection's members move about Manim's
one about-point. The class supplies Manim's defaults as its constructor computes them,
and the shape of its progress:

- `backwards=True` runs from the edited state to the subject as it stands (Manim's
  introducers build their *start* this way: `GrowFromPoint`, `FadeIn(shift=...)`): the
  progress an edit sees is `1 - rate_func(p)`.

What the recorded form inherits from the view is the view's to refuse: a shear, a turn
out of the plane, a read of the points themselves.
"""

from __future__ import annotations

from palladion.timeline.animation import Change

from ._base import ManimAnimation


class Recorded(ManimAnimation):
    """`self.target` is the subject's `.animate` chain, made afresh at each hand-over
    (`_set_up`), where the subclass records Manim's methods on it (`_record`): the
    members it reaches are the family's as it stands then, never as it stood at the
    author's line. A constructor only checks that its subjects are handles and keeps its
    arguments."""

    _SAID = None  # the name the author wrote, where this is a part of that animation

    def __init__(self, mobject, *, backwards: bool = False, **kwargs):
        super().__init__(mobject, **kwargs)
        self.backwards = backwards

    def _record(self, target) -> None:
        """Manim's edits of its target, called on the chain `target`."""

    def _set_up(self):
        # The chain is this animation's own description of its change, never an item of
        # the timeline. Its lag is given before its first method, where the chain orders
        # what it goes over; its rate function is this animation's, set when the changes
        # are asked (`changes`).
        vars(self)["target"] = self.mobjects[0].animate(lag_ratio=self.lag_ratio)
        self.target.site = self.site
        vars(self.target)["_made_seq"] = self._made_seq  # it says what it does at this one's line (`animate.fills`)
        self._record(self.target)
        return None

    def _shape(self, t):
        """The progress the recorded edits see at the rate function's argument `t` (a
        member's, lag applied: Manim's `get_sub_alpha`, reversed where it is)."""
        r = self.rate_func(1 - t if self.reverse_rate_function else t)
        return 1.0 - r if self.backwards else r

    def changes(self) -> list[Change]:
        self._ready()
        chain = self.target
        if chain._layout_calls:
            raise NotImplementedError(f"{type(self).__name__} of {self.mobjects[0]!r} would pose a layout container "
                                      "(its methods here are the container's own key pose): write the pose as "
                                      "`container.animate.<method>(...)` on the timeline")
        chain.rate_func = self._shape
        if "_goes_with" in vars(self):
            chain._goes_with = self._goes_with
        return chain.changes()

    def _check(self, compiler) -> None:
        from palladion.mobject.animate import refuse_filled_since

        super()._check(compiler)
        refuse_filled_since(compiler, self, self.target._left_unfilled(), self._SAID or type(self).__name__)

    def _handles(self) -> list:
        """The subject and the handles among the arguments the edits read (a mobject as a
        point): named when the item joins the timeline, before any chain exists."""
        return [self.mobjects[0], *self._read_handles()]

    def _read_handles(self) -> list:
        return []

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.__dict__.pop("target", None)  # recorded at the copy's own hand-over
        return new


__all__ = ["Recorded"]
