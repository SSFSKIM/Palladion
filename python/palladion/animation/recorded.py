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

from palladion.rate import smooth
from palladion.timeline.animation import Animation, Change

from ._base import HandOver


class Recorded(HandOver, Animation):
    """`self.target` is the subject's `.animate` chain: the subclass calls Manim's
    methods on it once, in its constructor."""

    def __init__(self, mobject, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0, key: str | None = None,
                 backwards: bool = False):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.backwards = backwards
        # The chain is this animation's own description of its change, never an item of
        # the timeline. Its lag is given before its first method, where the chain orders
        # the drawn members (and is not changed after); its rate function is this
        # animation's, set when the changes are asked (`changes`).
        self.target = mobject.animate(lag_ratio=lag_ratio)
        self.target.site = self.site

    def _shape(self, t):
        """The progress the recorded edits see at the rate function's argument `t`."""
        r = self.rate_func(t)
        return 1.0 - r if self.backwards else r

    def changes(self) -> list[Change]:
        chain = self.target
        if chain._layout_calls:
            raise NotImplementedError(f"{type(self).__name__} of {self.mobjects[0]!r} would pose a layout container "
                                      "(its methods here are the container's own key pose): write the pose as "
                                      "`container.animate.<method>(...)` on the timeline")
        chain.rate_func = self._shape
        return chain.changes()

    def _handles(self) -> list:
        return self.target._handles()

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.target = self.target._copy_tree({})
        return new


__all__ = ["Recorded"]
