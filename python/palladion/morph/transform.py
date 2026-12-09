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
- **The node** is made at the hand-over (`_set_up`, where the subjects' families are
  walked), once per place on the timeline (a copy makes its own) and re-pointed at each
  hand-over, keyed `<key>.morph` under the animation's `key=` (Z4's `child_key`); its
  interval is the animation's own (`_write_clips`), a lagged group's member's at its lag. Its stroke's join, cap
  and miter limit and its fill rule are the source's (the bake carries colours,
  opacities and width only).

Single paths only: a source or target with members of their own is Manim's family
alignment (`Transform` pairs the two families' members), which is M3's.
"""

from __future__ import annotations

import numpy as np

from palladion.animation._base import ManimAnimation
from palladion.animation.growing import STRAIGHT_PATH_THRESHOLD
from palladion.core import Morph
from palladion.mobject.handle import Mobject, family_nodes
from palladion.rate import smooth
from palladion.theme.constants import OUT
from palladion.timeline.animation import Change, _handles_only


def child_key(key: str | None, role: str) -> str | None:
    """The key of a node an animation keyed `key` makes (Z4's `child_key`)."""
    return None if key is None else f"{key}.{role}"


def _arc_about_out(path_arc, axis, what: str) -> float:
    """Manim's `path_along_arc(path_arc, axis)` as an arc about OUT, the plane's own: the
    engine's morph turns in its node's plane. An arc about IN is the same arc reversed.
    Below Manim's threshold the path is straight, and Manim reads no axis
    (`Transform.path_arc` takes `straight_path()` first)."""
    if abs(path_arc) < STRAIGHT_PATH_THRESHOLD:
        return 0.0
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
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    Differences from Manim: the target is read where it stands at the morph's end, where
    Manim copies it at the start; the two differ only if the target moves during the
    morph. Something that follows the source (`always_next_to(source)`) does not follow
    the morph, since the source stays still, off screen; nothing can follow the
    in-between shape yet. Following the target places it after the replacement only:
    the target is still and off screen until the morph ends. Opacity that changes during
    the morph (a fade of either end beside it, a target opacity that follows an
    expression) is not supported yet; nor are node opacities that differ between the
    ends beside a fill or stroke opacity that differs too, whose drawn opacity would be
    the product of two interpolations, where Manim's is one (`_check`)."""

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
        self._writes_opacity = True  # whether its changes write the morph node's opacity (`changes`)

    # -- the hand-over ---------------------------------------------------------------
    def _set_up(self) -> None:
        what = type(self).__name__
        source = _one_path(self.mobject, "source", what)
        target = _one_path(self.target_mobject, "target", what)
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
        """After emission: a writer of either end's node opacity that overlaps the morph
        is refused. The morph reads the source's opacity at its start and the target's at
        its end, and what a writer beside it leaves in between is not what Manim draws.
        And where the morph wrote no opacity (both ends at 1 as far as the clips written
        before it said, `_opaque`), a writer the timeline orders before it, written after
        it, is refused too: the morph took that end to be at 1."""
        super()._check(compiler)
        for role, handle in (("source", self.mobject), ("target", self.target_mobject)):
            for w in compiler.writers(handle.node, "opacity"):
                if w is self or compiler.before(self, w):
                    continue
                if not compiler.before(w, self):
                    raise NotImplementedError(
                        f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {type(w).__name__} changes its "
                        f"{role}'s opacity while it plays; a morph's opacity changing during it is not supported yet. "
                        "Fade before the morph, or fade the result after it")
                if not self._writes_opacity:
                    raise NotImplementedError(
                        f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {type(w).__name__} changes its "
                        f"{role}'s opacity before it and is written after it on the timeline, so the morph took that "
                        "opacity to be 1: write the fade before the morph in the timeline's order")
        self._check_opacity(compiler)

    def _check_opacity(self, compiler) -> None:
        """The node opacities the morph blends, as the clips written say: the target's is
        read at each instant of the morph, so it must be a number known at compile (not
        an expression, which may move while nothing writes it); and where either end's is
        not 1, the drawn opacity is the node's interpolation times the bake's, which is
        Manim's single interpolation only where the node opacity is the same constant at
        both ends (nothing moves it: a writer beside the morph is refused above) or the
        fill and stroke opacity are the same at both ends."""
        where = f"{type(self).__name__} at {self.site[0]}:{self.site[1]}"
        source, target = self.mobject.node, self.target_mobject.node
        ends = {role: compiler.held(n, "opacity", at=self) for role, n in (("source", source), ("target", target))}
        if ends["target"] is None:
            raise NotImplementedError(
                f"{where}: the morph blends toward its target's opacity, read at each instant, and the target's "
                "opacity is not a number known at compile (it follows an expression, or a clip whose end is not "
                "one), so it may move while the morph plays. Give the target a constant opacity, or fade the result "
                "after the morph")
        if ends["source"] is not None and ends["source"] == ends["target"]:
            return  # one constant node opacity: it times the bake's interpolation is Manim's
        for prop in ("fill_opacity", "stroke_opacity"):
            s, t = compiler.held(source, prop, at=self), compiler.held(target, prop, at=self)
            if s is None or t is None or s != t:
                raise NotImplementedError(
                    f"{where}: the node opacity is not the same constant at both ends (source "
                    f"{_shown(ends['source'])}, target {_shown(ends['target'])}) and the {prop.replace('_', ' ')} "
                    f"is not the same at both ends either (source {_shown(s)}, target {_shown(t)}): the drawn "
                    "opacity would be the product of two interpolations, where Manim's is one. Give both ends the "
                    "same node opacity (fade the target to the source's before the morph, or the source to 1) and "
                    "put the difference in the fill and stroke opacity, or morph at full opacity and fade after")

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
    def _write_clips(self, compiler, interval) -> None:
        """The morph node's bake spans the animation's own interval (a lagged group's
        member's included: the compile gives it one, at its lag)."""
        self.morph.node.during = interval

    def changes(self) -> list[Change]:
        self._ready()
        node = self.morph.node
        out = [Change(node, "morph_progress", lambda p, cur: (self.alpha(p),))]
        source, target = node.source, node.target
        self._writes_opacity = not (_opaque(source) and _opaque(target))
        if self._writes_opacity:
            start = source.read("opacity", captured=True)  # the source's at the start
            end = target.read("opacity")  # the target's, held from the left limit of the end

            def opacity(p, cur):
                a = self.alpha(p)
                return ((1 - a) * start + a * end,)

            out.append(Change(node, "opacity", opacity))
        return out


def _shown(held) -> str:
    return "not known at compile" if held is None else f"{held[0]:g}"


def _opaque(node) -> bool:
    """Whether `node`'s own opacity is the constant 1 as far as the compile has written:
    its authored base 1 and no clip of it (a fade): the property reads as its base number
    only while no clip is on it (a clip makes the read a tracked value). A writer beside
    the morph, or one before it written after it, is refused at the check
    (`ReplacementTransform._check`)."""
    value = node.opacity
    return isinstance(value, (int, float)) and not isinstance(value, bool) and value == 1


__all__ = ["ReplacementTransform"]
