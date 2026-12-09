"""The morph form, and `ReplacementTransform` (C3 V5, AD8; M3's pilot).

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim's `Transform.begin` aligns the source with a copy of the target (`align_data`),
`interpolate_submobject` moves the source's points along `path_func` and its style
toward the copy's, and `ReplacementTransform.clean_up_from_scene` puts the target in
the source's place. Here the source never changes: the animation owns a **morph node**
(the core's `Morph`), whose geometry and style the build bakes from the source at the
animation's start and the target at its end (aligned by Manim's rule, in the morph
node's parent space) and which the evaluator interpolates by `morph_progress`:

- **Presence and slot** (AD5). At the start the morph node replaces the source: the
  source goes off screen and the morph node comes on in its paint slot (the kernel's
  `replaces`). At the end the target comes on in the morph node's slot, and the morph
  node goes off. So the source's slot passes to the target through the morph node.
- **Change.** One clip: `morph_progress` is Manim's alpha (the rate function of
  progress, `alpha(p)`), so frame `k` of `n` draws Manim's `interpolate(k / n)`.
- **The node** is made at the hand-over (`_prepare`, where the subjects' families are
  walked), once per animation and re-pointed at each hand-over, keyed `<key>.morph`
  under the animation's `key=` (Z4's `child_key`); its interval is the animation's,
  given when its clip is written. Its stroke's join, cap and miter limit and its fill
  rule are the source's (the bake carries colours, opacities and width only).

What the source's readers see differs from Manim, a named difference: Manim's source
is the object that morphs, so a mobject that follows it (`always_next_to`) follows the
morph; here the source stays where it was, off screen, and the morph node is another
node.

Single paths only: a source or target with members of their own is Manim's family
alignment (`Transform` pairs the two families' members), which is M3's.
"""

from __future__ import annotations

import numpy as np

from palladion.animation._base import ManimAnimation
from palladion.core import Morph
from palladion.mobject.handle import Mobject, family_nodes
from palladion.rate import smooth
from palladion.theme.constants import OUT
from palladion.timeline.animation import Animation, Change, _handles_only


def child_key(key: str | None, role: str) -> str | None:
    """The key of a node an animation keyed `key` makes (Z4's `child_key`)."""
    return None if key is None else f"{key}.{role}"


def _kernel_replaces() -> bool:
    """Whether the timeline's kernel puts a handle in another's paint slot at an
    animation's start (`Animation.replaces`, V3)."""
    return "replaces" in vars(Animation)


def _arc_about_out(path_arc, axis, what: str) -> float:
    """Manim's `path_along_arc(path_arc, axis)` as an arc about OUT, the plane's own: the
    engine's morph turns in its node's plane. An arc about IN is the same arc reversed."""
    a = np.asarray(axis, dtype=float).reshape(-1)
    if a.shape != (3,) or not np.all(np.isfinite(a)):
        raise ValueError(f"{what}: path_arc_axis is a vector of 3 numbers, not {axis!r}")
    norm = float(np.linalg.norm(a))
    if norm == 0:  # Manim's normalize(axis, fall_back=OUT)
        return float(path_arc)
    if a[0] != 0 or a[1] != 0:
        raise NotImplementedError(f"{what}: an arc about {tuple(a)} leaves the plane; the morph's arc turns about OUT "
                                  "(or IN), in its node's plane")
    return float(path_arc) if a[2] > 0 else -float(path_arc)


def _one_path(handle, role: str, what: str):
    """The one node that draws `handle`: single paths only (family alignment is M3's)."""
    nodes = family_nodes([handle], what)
    if handle.node is None or len(nodes) != 1:
        raise NotImplementedError(f"{what}: its {role} {handle!r} has members of their own; morphing one family into "
                                  "another (Manim's family alignment of the two) is not available yet: morph single "
                                  "paths")
    return handle.node


class ReplacementTransform(ManimAnimation):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place."""

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0,
                 path_arc_axis=OUT, path_arc_centers=None, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool = True, introducer: bool = False, key: str | None = None):
        what = type(self).__name__
        _handles_only((target_mobject,), what)
        if path_func is not None:
            raise NotImplementedError(f"{what}: a path_func is Python run per frame; the engine's morph moves points "
                                      "straight or along an arc: give path_arc")
        if remover:  # Manim removes the source, then cannot find it to replace (Scene.replace)
            raise ValueError(f"{what}: remover=True takes the source off before the target replaces it, which Manim "
                             "refuses (Could not find it in scene)")
        if path_arc_centers is not None:
            raise NotImplementedError(f"{what}: path_arc_centers (Manim's path_along_circles) is not available; the "
                                      "engine's morph moves points straight or along an arc: give path_arc")
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.target_mobject = target_mobject
        self.path_arc, self.path_arc_axis = path_arc, path_arc_axis
        self._arc = _arc_about_out(path_arc, path_arc_axis, what)
        self.morph: Mobject | None = None  # the morph node's handle, made at the hand-over

    # -- the hand-over ---------------------------------------------------------------
    def _prepare(self) -> None:
        what = type(self).__name__
        source = _one_path(self.mobject, "source", what)
        target = _one_path(self.target_mobject, "target", what)
        if not _kernel_replaces():
            raise NotImplementedError(f"{what}: the kernel cannot put the morph node in its source's paint slot at the "
                                      "animation's start, nor take the source off screen there (V3's "
                                      "`Animation.replaces`, not on this base)")
        if self.morph is None:
            self.morph = Mobject(Morph(source, target, during=None, path_arc=self._arc))
        node = self.morph.node
        node.source, node.target = source, target
        node.key = node.key or child_key(self.key, "morph")
        for attr in ("fill_rule", "join", "cap", "miter_limit"):  # the stroke the bake does not carry
            if hasattr(source, attr):
                setattr(node, attr, getattr(source, attr))

    def _handles(self) -> list:
        return [*self.mobjects, self.target_mobject, *([self.morph] if self.morph is not None else [])]

    # -- presence (AD5) --------------------------------------------------------------
    def replaces(self):
        return [(self.morph, self.mobject)]

    def introduces(self):
        return ()

    def introduces_at_end(self):
        return [(self.target_mobject, self.morph)]

    def removes(self):
        return [self.morph]

    # -- change (AD7, AD8) -----------------------------------------------------------
    def emit(self, compiler, interval) -> None:
        if self.morph is None:  # a kernel that does not ask `_prepare` at the hand-over
            self._prepare()
        self.morph.node.during = interval
        super().emit(compiler, interval)

    def changes(self) -> list[Change]:
        return [Change(self.morph.node, "morph_progress", lambda p, cur: (self.alpha(p),))]


__all__ = ["ReplacementTransform"]
