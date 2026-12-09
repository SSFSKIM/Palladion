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
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.timeline.animation import Animation


class ManimAnimation(Animation):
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


__all__ = ["ManimAnimation"]
