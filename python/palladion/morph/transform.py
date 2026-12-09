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
  node goes off. So the source's slot passes to the target through the morph node,
  which paints in the source's `z_index` band (its authored value, copied at the
  hand-over). A chain inside one `Succession` (`a` into `b`, then `b` into `c`) is
  refused by the kernel, naming the `Sequential` that plays it as Manim's two plays do:
  Manim cleans a group's members up at its end, so `b` would come back after the second
  morph.
- **Change.** `morph_progress` is Manim's alpha (the rate function of progress,
  `alpha(p)`), so frame `k` of `n` draws Manim's `interpolate(k / n)`. The bake holds
  fill and stroke paint, not a node's own `opacity`; where the source's or the target's
  `opacity` is not the constant 1 (a fade cut short), the morph node's `opacity` runs
  from the source's at the start (captured) to the target's, on the same alpha. Where
  both are 1, nothing more is written.
- **The node** is made at the hand-over (`_prepare`, where the subjects' families are
  walked), once per place on the timeline (a copy makes its own) and re-pointed at each
  hand-over, keyed `<key>.morph` under the animation's `key=` (Z4's `child_key`); its
  interval is the animation's, given when its clip is written. Its stroke's join, cap
  and miter limit and its fill rule are the source's (the bake carries colours,
  opacities and width only).

A `ReplacementTransform` cannot be a member of a lagged group yet (`AnimationGroup`,
`LaggedStart`): its morph node needs the interval its clips span, which the kernel does
not give a member.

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


class KernelLacksReplaces(NotImplementedError):
    """The kernel cannot put a morph node in its source's paint slot at the start."""


class ReplacementTransform(ManimAnimation):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    Differences from Manim: the target is read where it stands at the morph's end, where
    Manim copies it at the start; the two differ only if the target moves during the
    morph. Something that follows the source (`always_next_to(source)`) does not follow
    the morph, since the source stays still, off screen; nothing can follow the
    in-between shape yet. Following the target places it after the replacement only:
    the target is still and off screen until the morph ends. Where the source's or the
    target's node opacity is below 1 and the fill or stroke opacity differs too, the drawn
    opacity is the product of two interpolations, where Manim's is one. Opacity that
    changes during the morph (a fade of either end beside it) is not supported yet."""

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
            raise KernelLacksReplaces(f"{what}: the kernel cannot put the morph node in its source's paint slot at the "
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
        node.z_index = source.base("z_index")  # the source's band: the slot passes a rank, not a band

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.morph = None  # each place on the timeline owns its morph node
        return new

    def _check(self, compiler) -> None:
        """After emission (V3's coming kernel asks it): a writer of either end's node
        opacity that overlaps the morph is refused. The morph reads the source's opacity
        at its start and the target's at its end, and what a writer beside it leaves in
        between is not what Manim draws."""
        writers, before = getattr(compiler, "writers", None), getattr(compiler, "before", None)
        if writers is None or before is None:  # a kernel without them does not ask this
            return
        for role, handle in (("source", self.mobject), ("target", self.target_mobject)):
            for w in writers(handle.node, "opacity"):
                if w is self or before(w, self) or before(self, w):
                    continue
                raise NotImplementedError(
                    f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {type(w).__name__} changes its "
                    f"{role}'s opacity while it plays; a morph's opacity changing during it is not supported yet. "
                    "Fade before the morph, or fade the result after it")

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
        node = self.morph.node
        out = [Change(node, "morph_progress", lambda p, cur: (self.alpha(p),))]
        source, target = node.source, node.target
        if not (_opaque(source) and _opaque(target)):
            start = source.read("opacity", captured=True)  # the source's at the start
            end = target.read("opacity")  # the target's, held from the left limit of the end

            def opacity(p, cur):
                a = self.alpha(p)
                return ((1 - a) * start + a * end,)

            out.append(Change(node, "opacity", opacity))
        return out


def _opaque(node) -> bool:
    """Whether `node`'s own opacity is the constant 1 as far as the compile has written:
    its authored base 1 and no clip of it (a fade). A clip a later leaf writes is not yet
    seen (V3's `may_change_during` will say)."""
    base = node.base("opacity")
    return isinstance(base, (int, float)) and base == 1 and not any(c.prop.name == "opacity" for c in node._clips)


__all__ = ["ReplacementTransform"]
