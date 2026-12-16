"""The play form's frame clock where the scene gives none.

A scene that plays (`s.play`, `s.wait`) and gives no `frame_clock` builds on Manim's frame
clock (`Scene.__init__`), except where it holds what only the exact clock defines
(`Scene._resolve_clock`). What this build cannot yet place on Manim's clock, and the exact
clock serves (a group nested in a group, a composite outside the admitted ones, three groups
in one play, an updater until V5's lift), is refused there with the exact clock as its
remedy: the author's one move. Such a refusal carries the mark `clock_only` (`clock_only`),
and where the play form chose the clock the scene builds on the exact one instead, with a
named warning (FRAME_CLOCK_FALLBACK), decided at the hand-over: the compile is tried on
Manim's clock first. A scene that gives `frame_clock="manim"` is refused as before. A wait
that gives `frozen_frame=` means something on Manim's clock alone, which the exact one
refuses, so there the refusal stands, naming it."""

from __future__ import annotations

import warnings

CODE = "FRAME_CLOCK_FALLBACK"
# Where a refusal's text turns to its remedy: what the warning leaves out of it.
_REMEDIES = (" Use the exact clock", " Use the default clock", " Build the scene without", " Build the scene on",
             " Build the narrated")


class FrameClockWarning(UserWarning):
    """FRAME_CLOCK_FALLBACK: `code`, and the message."""

    def __init__(self, message: str):
        self.code, self.text = CODE, message
        super().__init__(f"{CODE}: {message}")


def clock_only(e: BaseException) -> BaseException:
    """Marks `e`, a refusal under Manim's frame clock whose remedy is the exact clock, and
    returns it (`raise clock_only(NotImplementedError(...))`)."""
    e.clock_only = True
    return e


def handed_over(scene, hand_over):
    """`hand_over()` (the scene's hand-over and compile), on the exact clock where the scene
    plays, gives no frame clock, and Manim's clock refuses it with a `clock_only` refusal."""
    if scene._clock_given or not scene._plays or scene.frame_clock != "manim":
        return hand_over()
    try:
        return hand_over()
    except Exception as e:  # noqa: BLE001 - only a clock_only refusal is taken, every other raised again
        if not getattr(e, "clock_only", False):
            raise
        frozen = _frozen_waits(scene)
        if frozen:
            _name_frozen(e, frozen)
            raise
        said = str(e)
        for cut in _REMEDIES:
            said = said.split(cut, 1)[0]
    scene.frame_clock = "exact"  # a failed compile changed nothing (`Scene._handed_over`)
    file, line = scene._plays[0]._play_site
    warnings.warn_explicit(FrameClockWarning(
        f"this scene plays (s.play, s.wait) and gives no frame_clock, so it builds on Manim's frame clock, where "
        f"this build cannot yet place what it holds ({said.rstrip('.:; ')}); it builds on the exact clock instead, "
        "where a play's first and last frames may differ from Manim's by one, motion can lead or trail Manim by up "
        "to a frame within a play, and updaters step by the scene's true time. Give Scene(frame_clock=\"exact\") to choose that clock and drop this warning"),
        FrameClockWarning, file, line)
    try:
        return hand_over()
    except Exception:  # not a bake's record leaving the compile (`bake.record`), which keeps the clock it ran on
        scene.frame_clock = "manim"  # a refusal on the exact clock leaves the scene as it was given
        raise


def _frozen_waits(scene) -> list:
    """The played `Wait`s that give `frozen_frame=`, which the exact clock refuses."""
    from .animation import Wait

    found, stack = [], list(reversed(scene._plays))
    while stack:
        it = stack.pop()
        if isinstance(it, Wait) and it.frozen_frame is not None:
            found.append(it)
        stack.extend(reversed(getattr(it, "items", ())))
        stack.extend(reversed(getattr(it, "animations", ())))
    return found


def _name_frozen(e: BaseException, frozen: list) -> None:
    """Where a clock_only refusal cannot fall back for a `Wait(frozen_frame=...)`: the
    refusal says to drop it, after which the scene builds on the exact clock."""
    if "frozen_frame" in str(e):
        return  # its remedy names them already (the updaters' refusal)
    sites = ", ".join(f"{w.site[0].rsplit('/', 1)[-1]}:{w.site[1]}" if w.site else "an unknown line" for w in frozen)
    extra = (f" This scene gives no frame_clock, so it would build on the exact clock, but the Wait at {sites} gives "
             "frozen_frame=..., which only Manim's clock reads: drop it there, and the scene builds on the exact "
             "clock.")
    if len(e.args) == 1 and isinstance(e.args[0], str):
        e.args = (e.args[0] + extra,)
    else:
        e.add_note(extra.strip())
