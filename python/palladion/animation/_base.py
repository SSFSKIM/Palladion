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
adds `key=`. Where Manim's class takes the rest as `**kwargs` and passes them on, so does
the subclass, fixing what Manim's fixes by passing it itself: an author who gives a
keyword Manim's class fixes (`FadeIn(m, introducer=False)`) gets the `TypeError` Manim's
constructor raises.

A group of the vocabulary whose Manim class passes `**kwargs` to its `AnimationGroup`
(`Circumscribe`, `Blink`, `Broadcast`) takes the same five through `ManimGroup`: there
`remover` makes every member take its subject off at the group's end (Manim's
`clean_up_from_scene` sets each member's `remover`), `suspend_mobject_updating` freezes
the group's subjects (the compile reads the group's), `name` is kept, and
`reverse_rate_function` is kept and changes nothing, as in Manim (the group runs its own
rate function on its members' timings). `introducer` is Manim's: a `Succession`'s
`_setup_scene` puts the mobject of each member that does not introduce its own on
screen at the group's start (here its first member, which starts then, introduces them
too, set at the hand-over); an `AnimationGroup`'s only decides whether a play adds the
members' mobjects, and a play adds nothing here (what is animated is on screen by
`scene.add` or an introduction), so it changes nothing.

**Set up at the hand-over, emitted from what was set up.** What a class needs of its
subjects (the family, the drawn members a lag staggers, the pivot or box it reads as it
stands when the animation starts, a recorded chain) it sets up in `_set_up()`, which
`_prepare()` calls: the kernel asks `_prepare()` of every timeline item at the
hand-over, after the scene's tree settles and before any clip is written, and again at
each hand-over, so what is kept is made afresh each time. `changes()` (and whatever it
calls) reads what was kept through `_ready()`, never the family itself; a family walk
while clips are written would read a node an earlier leaf has animated, or declare an
equation's glyphs too late. What is kept is data, never a function of this instance's
progress: a wrapper's stand-in (a `ChangeSpeed`'s) is a shallow copy that shares it and
plays at the wrapper's rate and length, so progress is read in `changes()` (or
`_write_clips`), of the instance that writes.
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.timeline.animation import Animation
from palladion.timeline.composition import Succession


def _from_end_on(raw, p, end):
    """`raw`, at least 1 where `p` has reached `end` (a number, or an expression of it)."""
    from palladion import expr as X
    from palladion.expr import Expr

    if isinstance(p, Expr) or isinstance(raw, Expr):
        return X.where(p >= end, X.maximum(raw, 1.0), raw)
    return max(raw, 1.0) if p >= end else raw


class HandOver:
    """Set-up at the hand-over (the module's docstring), for a leaf and a group alike."""

    def _prepare(self) -> None:
        from ._direct import framing

        with framing() as framed:  # the members a direct form writes through an owner (`_direct`)
            self._prepared = self._set_up()
        self._framed = framed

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
        new.__dict__.pop("_framed", None)
        new.__dict__.pop("_introduces_too", None)  # set by its group's, if any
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
        """Manim's `get_sub_alpha`: the rate function of member `index`'s progress
        `p · full - index · lag` (`full = (count - 1) · lag + 1`), or of 1 minus it under
        `reverse_rate_function`. From the member's end on (`p ≥ (index · lag + 1) / full`)
        the progress is at least 1, exactly 1 at the end: in floating point the last
        member's `full - index · lag` can fall short of 1 (0.9999999999999999 for three
        members at lag 0.2), which would leave a reveal's range short of the whole path.
        Past the end it is Manim's, unclipped (a rate function sees the overshoot)."""
        lag = self.lag_ratio
        if count <= 1 or lag == 0:
            raw = p
        else:
            full = (count - 1) * lag + 1
            raw = _from_end_on(p * full - index * lag, p, (index * lag + 1) / full)
        return self.rate_func(1 - raw if self.reverse_rate_function else raw)

    def _check(self, compiler) -> None:
        """After emission: a member this animation moves through an owner's coordinates
        is refused where a clip may collapse that owner (`_direct.uncollapsed`). A class
        that checks more calls this too."""
        from ._direct import uncollapsed

        uncollapsed(self, compiler)

    def introduces(self):
        own = self.mobjects if self.introducer else ()
        return (*own, *self.__dict__.get("_introduces_too", ()))

    def removes(self):
        return self.mobjects if self.remover else ()


_GROUP_KEYWORDS = {"reverse_rate_function": False, "name": None, "remover": False, "suspend_mobject_updating": True,
                   "introducer": False}


class ManimGroup(HandOver):
    """Manim's base keywords on a group (the module's docstring): mixed in before the
    timeline's `AnimationGroup` (or `Succession`, `LaggedStart`), whose own keywords
    pass on."""

    def __init__(self, *animations, **kwargs):
        own = {k: kwargs.pop(k, v) for k, v in _GROUP_KEYWORDS.items()}
        super().__init__(*animations, **kwargs)
        self.reverse_rate_function, self.name = own["reverse_rate_function"], own["name"]
        self.remover, self.introducer = own["remover"], own["introducer"]
        self.suspend_mobject_updating = own["suspend_mobject_updating"]
        if self.remover:  # Manim's `clean_up_from_scene`: each member a remover, at the group's end
            _all_removers(self.animations)

    def _set_up(self):
        """Manim's `Succession._setup_scene` under `introducer`: what its members that do
        not introduce their own act on comes on screen at the group's start, so the leaf
        that starts then (the first member, or a group's or a wrapper's first leaf)
        introduces it as well; that leaf is a `ManimAnimation`, or the group is refused."""
        if isinstance(self, Succession) and self.animations:
            enter = tuple(a.mobject for a in self.animations if not getattr(a, "introducer", False)
                          and a.mobject is not None) if self.introducer else ()
            leaf = _first_leaf(self.animations[0])
            if isinstance(leaf, ManimAnimation):
                leaf._introduces_too = enter
            elif enter:
                raise NotImplementedError(
                    f"{type(self).__name__}(introducer=True) puts its members' subjects on screen at its start, "
                    f"through the animation that starts then, and that is {type(leaf).__name__}, which cannot "
                    "introduce them: put them on screen before it (`scene.add`, or an `Add` first)")
        return super()._set_up()


def _first_leaf(item):
    """The leaf that starts when `item` starts: a group's first member, what a wrapper
    stands for, followed down."""
    while True:
        held = item._stands_for()
        if held is not None:
            item = held
        elif getattr(item, "animations", None):
            item = item.animations[0]
        else:
            return item


def _all_removers(animations) -> None:
    for a in animations:
        a.remover = True
        _all_removers(getattr(a, "animations", ()))


__all__ = ["HandOver", "ManimAnimation", "ManimGroup"]
