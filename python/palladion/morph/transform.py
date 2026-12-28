"""`ReplacementTransform` and `Transform` (C3 AD8), on the form of `morphing.py`.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

The one that is on the screen afterwards is the one that changes, inside itself: `Transform(a, b)` is `a`, which then
looks like `b`; `ReplacementTransform(a, b)` is `b`, which stands in `a`'s place from the start, as `a` looks, and turns
into itself. So the object takes other plays, values and lines meanwhile, as at any time.
"""

from __future__ import annotations

from palladion.mobject.handle import Mobject, is_view
from palladion.rate import smooth
from palladion.theme.constants import OUT

from .family import align
from .morphing import Morphing, arc_about_out, child_key


def _wears_its_fill(item) -> None:
    """The lines after `item` that name its source mean the target's look, its fill or none among it
    (`animate.fills`), unless the rate brings the source back."""
    from palladion.mobject.animate import fills, say_fill
    from palladion.mobject.making_order import SEQ

    source, filled = item.mobject, fills(item.target_mobject)
    try:
        back = float(item.alpha(1.0)) == 0
    except Exception:  # noqa: BLE001 - a rate that gives no number here: not known to come back
        back = False
    if not back:
        vars(item)["_fill_line"] = line = next(SEQ)
        if not filled or not source._made_filled() or source.__dict__.get("_fill_said"):
            say_fill(source, line, filled)  # what it has said, or is made with, may say otherwise


def _same(item, one, what: str) -> tuple:
    """Two places, or two parts, that are the same in both drawings: a pair of them, or the name of a part of both."""
    ends = item.mobject, item.target_mobject
    if isinstance(one, str):
        one = one, one
    if not isinstance(one, (tuple, list)) or len(one) != 2:
        raise TypeError(f"{what}: same= is a list of pairs, a place of the first and the same of the second, `((0, 2), (.3, 2.4))`, or of the names of parts, not {one!r}")
    out = []
    for x, h in zip(one, ends):
        if isinstance(x, str):
            x = h[x]
        if isinstance(x, Mobject):
            if not any(m is x for m in h.get_family()):
                raise ValueError(f"{what}: same= names {x!r}, which is no part of {h!r}")
        else:
            try:
                x = tuple(float(v) for v in x)[:2]
            except (TypeError, ValueError):
                x = ()
            if len(x) != 2:
                raise TypeError(f"{what}: same= takes a place, (x, y), or a part of {h!r}, or its name, not {one!r}")
        out.append(x)
    return tuple(out)


def _as_one(item, as_one: bool | None, same) -> None:
    """Whether the two of `item` go as one shape, and what is the same in both."""
    what = type(item).__name__
    if as_one not in (None, True, False):
        raise TypeError(f"{what}: as_one= is True or False, not {as_one!r}")
    if as_one is False and len(same):
        raise ValueError(f"{what}: same= says what is the same in two drawings that go as one shape: leave out as_one=False")
    item.as_one, item.same = True if len(same) else as_one, tuple(_same(item, x, what) for x in ([same] if isinstance(same, str) else same))
    if item._goes_as_one() and item.lag_ratio:
        raise ValueError(f"{what}: one shape has no parts that go one after the other: leave out lag_ratio=, or as_one=")


class ReplacementTransform(Morphing):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    The target is on the screen from the start, where the source stands and as it looks, and goes to its own place and
    look. What acts on the target meanwhile (`target.animate.shift(...)`, a colour, a value it follows) adds to that.

    Between two sets of bars (`ax.plot_bars`) that differ in number, the bars split and join
    where they stand.

    `as_one=True`, and `same=`, take two drawings over as one shape, as they do for a `Transform`. The target keeps its parts."""

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0,
                 path_arc_axis=OUT, path_arc_centers=None, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool | None = None, introducer: bool = False, key: str | None = None,
                 as_one: bool | None = None, same=()):
        if remover:  # Manim removes the source, then cannot find it to replace (Scene.replace)
            raise ValueError(f"{type(self).__name__}: remover=True takes the source off before the target replaces "
                             "it, which Manim refuses (Could not find it in scene)")
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)
        _as_one(self, as_one, same)
        _wears_its_fill(self)

    # Bars into other bars draw what is between the two themselves (`Bars._draw_change`).
    _own_changes = _between = None

    def _set_up(self):
        draw = None if type(self) is not ReplacementTransform or self.as_one or is_view(self.mobject) else getattr(
            self.mobject, "_draw_change", None)
        between, own, *self._places = (None if draw is None else draw(self)) or (None, None, {}, {})
        self.__dict__.update(_own_changes=own, _between=between, _changes_shape=own is None)

    def _out_of(self, end: bool = False) -> dict:
        return super()._out_of(end) if self._between is None else self._places[end]

    def changes(self) -> list:
        return [] if self._own_changes is None else self._own_changes()

    def _plan_as(self, compiler, item) -> None:
        if self._own_changes is None:
            super()._plan_as(compiler, item)

    def replaces(self):
        return super().replaces() if self._between is None else [(self._between, self.mobject)]

    def introduces_at_end(self):
        return [] if self._between is None else [(self.target_mobject, self._between)]

    def removes(self):
        return super().removes() if self._between is None else [self._between]

    def drawn_elsewhere(self) -> list:
        """`(handle, partner, span)` for each handle this draws through another node, which an
        updater's read of the handle does not see (`animation.updaters`): `partner` the
        handle Manim's becomes (None where none is known), `span` "play" or
        "play_and_after". Here the source, which the target stands for from the start."""
        return [(self.mobject, self.target_mobject, "play_and_after")]


class Transform(Morphing):
    """Morphs `mobject` into the look of `target_mobject`, and stays: `mobject` is still what is on the screen, and what
    later lines name, move and colour. The target never comes on screen (use ReplacementTransform for that).

    Its place goes to the target's, as `.animate.shift` would take it there: what else moves it meanwhile adds, so with a
    `shift` beside it, or in a group that moves, it ends at the target's place and that much further. What places it by a
    value goes on doing so: a label that an updater or `always.next_to` holds at a dot changes its shape at the dot, and
    only along an axis that the value leaves alone does it go to the target's place. It turns, grows, fades and takes a
    colour from other plays while it changes. One that begins while another of the same object still runs goes on from the
    shape it has then.

    Where the target has more parts, `mobject[i]` and `len(mobject)` stay what they were: what is added belongs to the
    whole. It moves and is coloured with `mobject`, and stays as it is where one part alone is moved, coloured, taken out
    or replaced. Where the target has fewer, the parts left over end as nothing.

    **`as_one=True`** is for two whole drawings, however each is built. Two poses of one figure go as an in-between artist would
    draw them: each limb turns where it is joined, as long and as thick as it is, a head stays a head, and what only one of the
    two shows comes out from behind what hides it. It finds out by itself which part is which, by form, paint and place. Two
    different things, a logo and an animal, are one shape that bends, its paint going over on the way, and melts only as far as
    the two are unlike. Where either is or holds a picture (`ImageMobject`) it goes so without being asked, for a picture has no
    parts. `same=[((0, 2), (.3, 2.4)), "tail", ...]` says what is the same where that isn't found: places, each where it is seen
    as the change begins, a part of either, or the name of one that both have. It implies `as_one`. Afterwards `mobject` draws the target as one thing: what acts on one of its former parts
    is refused, and a `ReplacementTransform` leaves an object with parts.

    `saved = m.copy()` after a play keeps `m` as that play leaves it, and `Transform(m, saved)`
    brings `m` back to it (Manim's `save_state` and `Restore`); the camera's frame too,
    `saved = frame.copy()` and `Transform(frame, saved)`.
    """

    _stays = _takes_up = True
    _mapped_props = ("translation",)  # where a value places it on one axis, it goes on from its new place on the other

    def __new__(cls, *args, replace_mobject_with_target_in_scene: bool = False, **kwargs):
        if len(args) == 2 and cls is Transform and not isinstance(args[0], Mobject):
            from palladion.plot.camera import CameraFrame, SavedFrame

            if isinstance(args[0], CameraFrame) and isinstance(args[1], SavedFrame):
                return args[0].animate(**kwargs).back_to(args[1])
        if replace_mobject_with_target_in_scene:  # Manim's ReplacementTransform, which it is
            return ReplacementTransform(*args, **kwargs)
        return super().__new__(cls)

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, run_time=1.0,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool | None = None,
                 introducer: bool = False, key: str | None = None, as_one: bool | None = None, same=()):
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)
        _as_one(self, as_one, same)
        _wears_its_fill(self)

    def __getattr__(self, name: str):
        if vars(self).get("_of_a_chain") and not name.startswith("_") and hasattr(type(self.mobject), name):
            raise AttributeError(
                f"`.animate.become(...).{name}(...)`: a change of shape is an animation by itself. Write the two side by side, "
                f"`scene.play(mob.animate.become(other), mob.animate.{name}(...))`: they go together", name=name, obj=self)
        return super().__getattr__(name)

    @property
    def _reshapes(self):
        return self.mobject

    def _drawn_by(self):
        return self.mobject

    def _families(self, tree):
        self._aligned = tree(self.mobject)
        return self._pair_ends(self._aligned, tree(self.target_mobject))

    def _plan_as(self, compiler, item) -> None:
        """Each member that draws has a fill from here on where what it goes to has one."""
        from palladion.mobject.animate import fills, say_fill

        super()._plan_as(compiler, item)
        if (line := vars(self).get("_fill_line")) is not None:
            for pair in self._shape.pairs:
                if pair.own and pair.target.handle is not None:
                    say_fill(pair.source.by or pair.source.handle, line, fills(pair.target.handle, line))

    def _pair_ends(self, source, target):
        return align(source, target, type(self).__name__)

    def replaces(self):
        return []

    def _comes_on(self) -> list:
        """What is put on the screen where it is not there yet: Manim's play adds its subject."""
        return [self.mobject]


__all__ = ["ReplacementTransform", "Transform", "arc_about_out", "child_key"]
