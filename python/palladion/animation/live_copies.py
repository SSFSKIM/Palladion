"""The table of live copies (V5's emitter, head 2's cut C5; V5's plan, "The table of live
copies"): for each Manim 0.20.1 animation class, which copies of its object it makes, when,
and in what order its `update_mobjects` calls them. It is data, an input of the calls'
producer (`calls`), never a count: how many calls a frame holds is the producer's executed
order over these copies, the masks of the groups and the scene's lists.

Derived from `tests/parity/goldens/live_copies.json` (V10's records of the pinned release,
`tests/parity/generators/live_copies.py`), whose rows its test reads back
(`tests/test_live_copies_table.py`): for a row at top level, the copies whose updaters
run in each frame, in order; for one in a group, those the group's suspension leaves live.

A row is `Row(suspends, copies)`:

- `suspends`: the class's default `suspend_mobject_updating` (Manim's `Animation`'s is True;
  `UpdateFromFunc`'s, `UpdateFromAlphaFunc`'s and `Wait`'s are False). An item's own flag,
  where it has one, is read in its place.
- `copies`: `(attribute, kind, made)` in the order `update_mobjects` calls them, which is
  `get_all_mobjects()` less the animation's own `mobject` (Manim's `Animation`:
  `starting_mobject`; `Transform`: `starting_mobject`, `target_mobject`, `target_copy`). `kind`
  is the `schedule.CopyRef` kind the call is bound to. `made` is when the copy is made of the
  object's family as it then stands, which fixes the suspended flag it inherits (Manim's copy
  copies `updating_suspended` and the updater list): "begin", inside the animation's
  `begin` before it suspends its object (Manim's `Transform.begin` makes `target_mobject`
  and `target_copy`, then `Animation.begin` the starting copy, then suspends), so at top
  level live and in an `AnimationGroup`, which suspends its group first, born suspended;
  "construction", when the play's arguments are evaluated (`.animate`'s and
  `MoveToTarget`'s target, `generate_target`), before anything of the play begins; "given",
  the author's target (`Transform`'s `target_mobject` is the target itself, whose own updaters
  its `update_mobjects` runs, and `target_copy` its copy), which the producer plays only where
  the target's family carries no updater.
- `group`: the animation's object is `Group(mobject, target.copy())` (`FadeTransform`), so its
  copies are copies of that group, the object's family first.

A class recorded whose calls the producer does not place (`TransformFromCopy`, which runs its
target's own updaters a second time each frame; `ShowPassingFlash`, which plays a copy the
scene holds) is in `UNBOUND` with what it makes: the producer refuses it where an updater
reaches it, and plays it where none does.
"""

from __future__ import annotations

from typing import NamedTuple


class Row(NamedTuple):
    suspends: bool
    copies: tuple  # (attribute, kind, made)
    group: bool = False  # its object is `Group(mobject, target.copy())` (`FadeTransform`)


_START = ("starting_mobject", "start", "begin")
_TARGET_AT_BEGIN = ("target_mobject", "target", "begin")
_TARGET_AT_CONSTRUCTION = ("target_mobject", "target", "construction")
_TARGET_COPY = ("target_copy", "target_copy", "begin")
_TARGET_GIVEN = ("target_mobject", "target", "given")
_TARGET_COPY_GIVEN = ("target_copy", "target_copy", "given")

# Manim's class name -> its row. Each row is pinned by `live_copies.json`'s rows of that class.
TABLE: dict[str, Row] = {
    # `_Fade(Transform)`: FadeIn's target is its object itself, which `update_mobjects` leaves out
    "FadeIn": Row(True, (_START, _TARGET_COPY)),
    "FadeOut": Row(True, (_START, _TARGET_AT_BEGIN, _TARGET_COPY)),
    "Indicate": Row(True, (_START, _TARGET_AT_BEGIN, _TARGET_COPY)),
    "Rotate": Row(True, (_START, _TARGET_AT_BEGIN, _TARGET_COPY)),
    # `mob.animate` is `_MethodAnimation(MoveToTarget)`: its target is generated at the line
    "_MethodAnimation": Row(True, (_START, _TARGET_AT_CONSTRUCTION, _TARGET_COPY)),
    "MoveToTarget": Row(True, (_START, _TARGET_AT_CONSTRUCTION, _TARGET_COPY)),
    # `ShowPartial`: the starting copy alone
    "Create": Row(True, (_START,)),
    # `DrawBorderThenFill.begin` makes its outline before `Animation.begin`
    "Write": Row(True, (_START, ("outline", "outline", "begin"))),
    # `Transform` subclasses whose target is the object itself (left out), its copy made at begin
    "GrowFromCenter": Row(True, (_START, _TARGET_COPY)),
    "GrowFromEdge": Row(True, (_START, _TARGET_COPY)),
    "GrowFromPoint": Row(True, (_START, _TARGET_COPY)),
    "GrowArrow": Row(True, (_START, _TARGET_COPY)),
    # a target the author gives: `target_mobject` is that object itself (its own updaters run each
    # frame) and `target_copy` its copy ("given": played only where the target's family carries none)
    "Transform": Row(True, (_START, _TARGET_GIVEN, _TARGET_COPY_GIVEN)),
    "ReplacementTransform": Row(True, (_START, _TARGET_GIVEN, _TARGET_COPY_GIVEN)),
    # its object is `Group(mobject, target.copy())` (`group`): copies of that group, whose first
    # member is the object's ("given" target copy: played only where the target carries none)
    "FadeTransform": Row(True, (_START, ("ending_mobject", "ending", "begin")), group=True),
    # its object is a Dot of its own, which no author's updater reaches
    "FocusOn": Row(True, ()),
    "UpdateFromFunc": Row(False, (_START,)),
    "UpdateFromAlphaFunc": Row(False, (_START,)),
    "Wait": Row(False, ()),
}

# Recorded, and not played here: what each makes.
UNBOUND: dict[str, str] = {
    "TransformFromCopy": "a copy of its source and runs its target's own updaters a second time each frame",
    "ShowPassingFlash": "a starting copy of its object, and plays a copy the scene holds",
}

# The SDK classes Manim names otherwise (as played): `mob.animate` is the SDK's AnimationBuilder.
MANIM_NAME = {"AnimationBuilder": "_MethodAnimation"}


def manim_name(item) -> str:
    """The Manim class an SDK animation item plays as (`MANIM_NAME`, else its own class's)."""
    name = type(item).__name__
    return MANIM_NAME.get(name, name)
