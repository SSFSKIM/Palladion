"""Manim's base keywords, for every animation of the vocabulary (C3 V5).

Manim's `Animation.__init__` takes, beside `run_time`, `rate_func` and `lag_ratio`, five
keywords that each of its subclasses passes through `**kwargs` and an author may give to
any animation: `reverse_rate_function`, `name`, `remover`, `suspend_mobject_updating`
and `introducer`. Four of them change what is drawn. A class of `palladion.animation`
subclasses `ManimAnimation` (not the timeline's `Animation`) and passes them through,
so they mean here what they mean in Manim, with Manim's defaults:

- `reverse_rate_function=False`: member `index` of `count` has progress
  `rate_func(1 - (value - lower))` (`Animation.get_sub_alpha`, operation for operation),
  in `alpha`; a class that applies its rate function itself (Manim's own
  `interpolate_mobject`) reads `self.reverse_rate_function` as Manim's does.
- `introducer=False`: the subjects are put on screen at the start (`introduces`, Manim's
  `_setup_scene`); `remover=False`: taken off at the end (`removes`,
  `clean_up_from_scene`). A class whose presence is not its subjects' (a morph's
  target) overrides `introduces` / `removes` / `introduces_at_end` as before.
- `suspend_mobject_updating=True`: the compile freezes what the subjects' families
  follow while the animation plays (AD7). The keyword sets the instance's value, so a
  class whose Manim counterpart turns suspension off passes `False` to this constructor,
  as Manim's does (`MoveAlongPath`, `ShowIncreasingSubsets`); a class attribute alone is
  overridden by the keyword's default.
- `name`: Manim's display name; kept, and draws nothing.

A subclass keeps Manim's own signature (its positional parameters and their defaults,
and the keywords its Manim class fixes, such as `Write`'s `introducer`, left out) and
adds `key=`.

**Set up at the hand-over, emitted from what was set up.** What a class needs of its
subjects (the family, the drawn members a lag staggers, the pivot or box it reads as it
stands when the animation starts, a recorded chain) it sets up in `_set_up()`, which
`_prepare()` calls: the kernel asks `_prepare()` of every timeline item at the
hand-over, after the scene's tree settles and before any clip is written, and again at
each hand-over, so what is kept is made afresh each time. `changes()` (and whatever it
calls) reads what was kept through `_ready()`, never the family itself; a family walk
while clips are written would read a node an earlier leaf has animated, or declare an
equation's glyphs too late.
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.timeline.animation import Animation


class HandOver:
    """Set-up at the hand-over (the module's docstring), for a leaf and a group alike."""

    def _prepare(self) -> None:
        self._prepared = self._set_up()

    def _set_up(self):
        """What `changes()` is written from, made at the hand-over; nothing by default."""
        return None

    def _ready(self):
        """What the hand-over set up for this compile."""
        if "_prepared" not in self.__dict__:
            raise RuntimeError(f"internal error: {type(self).__name__}'s clips are written before the hand-over asked "
                               "its _prepare() (the kernel asks every timeline item, before any clip)")
        return self._prepared

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.__dict__.pop("_prepared", None)  # a copy is set up at its own hand-over
        return new


class ManimAnimation(HandOver, Animation):
    """The timeline's `Animation` with Manim's base keywords (the module's docstring)."""

    def __init__(self, *mobjects, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool = True, introducer: bool = False, key: str | None = None):
        super().__init__(*mobjects, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.reverse_rate_function, self.name = reverse_rate_function, name
        self.remover, self.introducer = remover, introducer
        self.suspend_mobject_updating = suspend_mobject_updating

    def alpha(self, p, index: int = 0, count: int = 1):
        if not self.reverse_rate_function:
            return super().alpha(p, index, count)
        lag = self.lag_ratio
        full = (count - 1) * lag + 1
        return self.rate_func(1 - (p * full - index * lag))

    def introduces(self):
        return self.mobjects if self.introducer else ()

    def removes(self):
        return self.mobjects if self.remover else ()


__all__ = ["HandOver", "ManimAnimation"]
