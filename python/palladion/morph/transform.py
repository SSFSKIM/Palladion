"""`ReplacementTransform` (C3 AD8; V5 M3), on the morph form of `morphing.py`.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim's `Transform.begin` aligns the source with a copy of the target (`align_data`),
`interpolate_submobject` moves the source's points along `path_func` and its style
toward the copy's, and `ReplacementTransform.clean_up_from_scene` puts the target in
the source's place. Here the source never changes: the animation owns the morph nodes
of `morphing.py`, one per pair of Manim's family alignment (`family.py`):

- **Presence and slot** (AD5). At the start the morph's drawn node replaces the source:
  the source goes off screen and the drawn node comes on in its paint slot (the
  kernel's `replaces`). At the end the target comes on in that slot, and the drawn node
  goes off. So the source's slot passes to the target through the drawn node, which
  paints in the source's `z_index` band (its authored value, copied at the hand-over).
  A chain inside one `Succession` (`a` into `b`, then `b` into `c`) is refused by the
  kernel, naming the `Sequential` that plays it as Manim's two plays do: Manim cleans
  a group's members up at its end, so `b` would come back after the second morph.
- **Change.** Each pair's `morph_progress` is Manim's alpha of that member (the rate
  function of progress, lagged over the aligned members by `lag_ratio`), so frame `k`
  of `n` draws Manim's `interpolate(k / n)`.
- **In a lagged group** (`AnimationGroup`, `LaggedStart`) it is a member like any
  other, begun with the group as Manim begins every member: its ends are sampled on the
  group's interval and its progress runs over its own window (`morphing.py`).
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.theme.constants import OUT

from .morphing import Morphing, arc_about_out, child_key


class ReplacementTransform(Morphing):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    Differences from Manim: the target is read where it stands at the morph's end, where
    Manim copies it at the start; the two differ only if the target moves during the
    morph. Something that follows the source (`always_next_to(source)`) does not follow
    the morph, since the source stays still, off screen: follow `t.morph`, the handle
    that draws it (`morphing.py`). Opacity that changes during the morph (a fade of
    either end beside it) is not supported yet, nor two ends of different node opacity
    whose fill and stroke opacities keep no one ratio (`morphing.py`)."""

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0,
                 path_arc_axis=OUT, path_arc_centers=None, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool = True, introducer: bool = False, key: str | None = None):
        if remover:  # Manim removes the source, then cannot find it to replace (Scene.replace)
            raise ValueError(f"{type(self).__name__}: remover=True takes the source off before the target replaces "
                             "it, which Manim refuses (Could not find it in scene)")
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)

    def drawn_elsewhere(self) -> list:
        """`(handle, partner, span, pairs)` for each handle this draws through another node,
        which an updater's read of the handle does not see (`animation.updaters`): `partner`
        the handle Manim's becomes (None where none is known), `span` "play" or
        "play_and_after", `pairs` the aligned ends `(the handle's side, the partner's)` the
        play draws (`family.align`). Here the source, turned into the target through the
        play, and wearing the target's place and style after it."""
        return [(self.mobject, self.target_mobject, "play_and_after", self._families())]


__all__ = ["ReplacementTransform", "arc_about_out", "child_key"]
