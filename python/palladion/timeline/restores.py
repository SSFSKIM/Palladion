"""Which removers restore their object in Manim's clean-up: a closed list by class identity
(C3's (a)∧(b) ruling on the nested-Succession clean-up refusal, `Compiler._check_clean_ups`).

Manim CE 0.20.1 runs every animation's `clean_up_from_scene` when the outermost play ends
(`AnimationGroup.clean_up_from_scene`, composition.py:110-115, delegates to each member).
For the classes in `RESTORING` that clean-up restores the object (an `interpolate(0)`, a
re-partial, a `restore()`), so where the remover ends before the play does Manim draws the
object as the remover leaves it until then, and restores it only at the clean-up. The
classes in `RESTORE_FREE` run the base clean-up (animation.py:229-242: `_on_finish`, then
`scene.remove` for a remover) or `Transform`'s (transform.py:218-221: the base's, then a
`scene.replace`, a change of the list and no restore of state). A class in neither list is
taken as restoring (fail closed). Each entry names the SDK class, matched by `issubclass`
on the resolved class (never by name), the Manim class or classes it stands for with their
lines, and the SDK classes reviewed under it (`covers`, which `test_restores.py` holds to
every SDK class that resolves to the entry). Lines are those of the pinned release's
`manim/animation/` sources."""

from __future__ import annotations

import importlib
from dataclasses import dataclass


@dataclass(frozen=True)
class Entry:
    sdk: str  # "module:Class" of the SDK
    manim: str  # the Manim class (or classes) it stands for, with their lines
    clean_up: str  # the clean-up it runs there, with its lines
    covers: tuple = ()  # the SDK subclasses reviewed under it (by name, for the test's reading only)


_BASE = "animation.py:229-242, the base clean-up (`_on_finish`; `scene.remove` for a remover)"
_TRANSFORM = "transform.py:218-221, Transform's (the base's, then `scene.replace`: a list change)"

RESTORING = (
    Entry("palladion.animation.fading:FadeOut", "FadeOut, fading.py:146 (remover at :185)",
          "fading.py:190-192: the base's, then `self.interpolate(0)`"),
    Entry("palladion.animation.indication:ShowPassingFlash", "ShowPassingFlash, indication.py:274 (remover at :312)",
          "indication.py:322-325: the base's, then `submob.pointwise_become_partial(start, 0, 1)` for each member"),
    Entry("palladion.morph.fade:FadeTransform", "FadeTransform, transform.py:794; FadeTransformPieces, :894",
          "transform.py:887-891: the base's, `scene.remove(self.mobject)`, `self.mobject[0].restore()`, then "
          "`scene.add(self.to_add_on_completion)`", ("FadeTransformPieces",)),
    Entry("palladion.morph.matching:TransformMatchingShapes",
          "TransformMatchingShapes, transform_matching_parts.py:172 (TransformMatchingAbstractBase, :26)",
          "transform_matching_parts.py:155-161: `anim.interpolate(0)` for each part, then the removes and the add"),
)

DELEGATING = (
    Entry("palladion.animation.speedmodifier:ChangeSpeed", "ChangeSpeed, speedmodifier.py:23",
          "speedmodifier.py:292-293: `self.anim.clean_up_from_scene(scene)`, the held animation's (recorded: "
          "the row CS_succession_gap, where the held FadeOut's object is taken off and left whole at the "
          "play's clean-up though ChangeSpeed's own `is_remover()` is False)"),
)

RESTORE_FREE = (
    Entry("palladion.morph.morphing:Morphing",
          "Transform, transform.py:57; ReplacementTransform, :252; TransformFromCopy, :306; ClockwiseTransform, "
          ":316; CounterclockwiseTransform, :356", _TRANSFORM,
          ("Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform",
           "_Matched")),
    Entry("palladion.mobject.animate:AnimationBuilder", "_MethodAnimation, transform.py:442 (MoveToTarget, :405)",
          _TRANSFORM),
    Entry("palladion.animation.fading:FadeIn", "FadeIn, fading.py:98 (_Fade(Transform), :34)", _TRANSFORM),
    Entry("palladion.animation.growing:GrowFromPoint",
          "GrowFromPoint, growing.py:49; GrowFromCenter, :102; GrowFromEdge, :136; GrowArrow, :176; "
          "SpinInFromNothing, :214", _TRANSFORM, ("GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing")),
    Entry("palladion.animation.indication:Indicate", "Indicate, indication.py:125", _TRANSFORM),
    Entry("palladion.animation.indication:FocusOn", "FocusOn, indication.py:72 (remover at :109)", _TRANSFORM),
    Entry("palladion.animation.rotation:Rotate", "Rotate, rotation.py:115", _TRANSFORM),
    Entry("palladion.animation.transform:FadeToColor", "FadeToColor, transform.py:543", _TRANSFORM),
    Entry("palladion.animation.transform:ScaleInPlace", "ScaleInPlace, transform.py:561; ShrinkToCenter, :579",
          _TRANSFORM, ("ShrinkToCenter",)),
    Entry("palladion.animation.transform:CyclicReplace", "CyclicReplace, transform.py:703; Swap, :749", _TRANSFORM,
          ("Swap",)),
    Entry("palladion.animation.pointwise:_PointwiseWarp",
          "ApplyPointwiseFunction, transform.py:502; ApplyComplexFunction, :688; ApplyMatrix, :637 (ApplyMethod, :453)",
          _TRANSFORM, ("ApplyPointwiseFunction", "ApplyComplexFunction", "ApplyMatrix", "MatrixTransform")),
    Entry("palladion.animation.pointwise:ApplyPointwiseFunctionToCenter",
          "ApplyPointwiseFunctionToCenter, transform.py:533", _TRANSFORM),
    Entry("palladion.animation.specialized:_Restore", "Restore, transform.py:597 (Broadcast's member, specialized.py:93)",
          _TRANSFORM),
    Entry("palladion.animation.creation:_Prepared",
          "ShowPartial, creation.py:102; Create, :140; Uncreate, :180 (remover at :201); DrawBorderThenFill, :213; "
          "Write, :291; Unwrite, :371 (Write's remover=reverse, :333-334); SpiralIn, :423; ShowIncreasingSubsets, "
          ":492; ShowSubmobjectsOneByOne, :633", _BASE,
          ("ShowPartial", "Create", "Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn",
           "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne")),
    Entry("palladion.animation.rotation:Rotating", "Rotating, rotation.py:21", _BASE),
    Entry("palladion.animation.movement_warp:Homotopy",
          "Homotopy, movement.py:31; SmoothedVectorizedHomotopy, :111; ComplexHomotopy, :124; ApplyWave, "
          "indication.py:358", _BASE, ("SmoothedVectorizedHomotopy", "ComplexHomotopy", "ApplyWave")),
    Entry("palladion.animation.movement:MoveAlongPath", "MoveAlongPath, movement.py:173", _BASE),
    Entry("palladion.animation.phaseflow:PhaseFlow", "PhaseFlow, movement.py:145", _BASE),
    Entry("palladion.animation.indication:Wiggle", "Wiggle, indication.py:488", _BASE),
    Entry("palladion.animation.indication:_SetOpacity", "UpdateFromFunc, updaters/update.py:18 (Blink's member)", _BASE),
    Entry("palladion.tex.changing:_ValueChange", "ChangingDecimal, numbers.py:17; ChangeDecimalToValue, :74", _BASE,
          ("ChangingDecimal", "ChangeDecimalToValue")),
    Entry("palladion.animation.add:Add", "Add, animation.py:641", "animation.py:715: `pass`"),
)


def _resolve(entries) -> tuple:
    out = []
    for e in entries:
        module, name = e.sdk.split(":")
        out.append((getattr(importlib.import_module(module), name), e))
    return tuple(out)


_RESOLVED: dict = {}


def resolved() -> dict:
    """`{"restoring" | "delegating" | "restore_free": ((class, Entry), ...)}`, resolved once."""
    if not _RESOLVED:
        _RESOLVED.update(restoring=_resolve(RESTORING), delegating=_resolve(DELEGATING),
                         restore_free=_resolve(RESTORE_FREE))
    return _RESOLVED


def entry_of(leaf) -> tuple[str, Entry | None]:
    """`(kind, entry)` for `leaf`'s class: the restoring list first, then the delegating one,
    then the restore-free one; `("unlisted", None)` for a class in none (taken as restoring)."""
    return entry_of_class(type(leaf))


def entry_of_class(cls) -> tuple[str, Entry | None]:
    """`entry_of` for a class."""
    got = resolved()
    for kind in ("restoring", "delegating", "restore_free"):
        for listed, e in got[kind]:
            if issubclass(cls, listed):
                return kind, e
    return "unlisted", None


def restores(leaf) -> bool:
    """Whether Manim's clean-up of `leaf`'s class restores its object: a restoring class, a
    delegating one whose held animation restores, or a class on no list (fail closed)."""
    kind, _ = entry_of(leaf)
    if kind == "delegating":
        held = getattr(leaf, "anim", None)
        return held is None or restores(held)
    return kind != "restore_free"


__all__ = ["DELEGATING", "RESTORE_FREE", "RESTORING", "Entry", "entry_of", "entry_of_class", "resolved", "restores"]
