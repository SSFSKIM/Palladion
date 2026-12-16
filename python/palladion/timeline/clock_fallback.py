"""The play form's frame clock where the scene gives none, until V5's lift of the updater
refusal under Manim's clock lands, when this module goes (with its call in `Scene._to_wire`
and its tests).

A scene that plays (`s.play`, `s.wait`) and gives no `frame_clock` builds on Manim's frame
clock (`Scene.__init__`). Under that clock this build refuses every updater
(`animation.updaters._refuse_frame_clock`), so a Manim scene with an updater would be
refused with a remedy its author never wrote the opposite of. Decided at the hand-over: the
compile is tried on Manim's clock, and where that one refusal is what stops it, the scene
builds on the exact clock with a named warning (FRAME_CLOCK_FALLBACK). A scene that gives
`frame_clock="manim"` is refused as before. A wait that gives `frozen_frame=` means
something on Manim's clock alone, so there the refusal stands: it names dropping it, after
which the scene builds here."""

from __future__ import annotations

import warnings

CODE = "FRAME_CLOCK_FALLBACK"


class FrameClockWarning(UserWarning):
    """FRAME_CLOCK_FALLBACK: `code`, and the message."""

    def __init__(self, message: str):
        self.code, self.text = CODE, message
        super().__init__(f"{CODE}: {message}")


def handed_over(scene, hand_over):
    """`hand_over()` (the scene's hand-over and compile), on the exact clock where the scene
    plays, gives no frame clock, and Manim's clock refuses its updaters."""
    if scene._clock_given or not scene._plays or scene.frame_clock != "manim":
        return hand_over()
    try:
        return hand_over()
    except Exception as e:  # noqa: BLE001 - only the updater refusal is taken, every other raised again
        if not _the_clock_refusal(e) or _frozen_waits(scene):
            raise
        subject = str(e).split(" under Manim's frame clock", 1)[0]
    scene.frame_clock = "exact"  # a failed compile changed nothing (`Scene._handed_over`)
    file, line = scene._plays[0]._play_site
    warnings.warn_explicit(FrameClockWarning(
        f"this scene plays (s.play, s.wait) and gives no frame_clock, so it builds on Manim's frame clock, under "
        f"which this build does not yet write updaters ({subject}); it builds on the exact clock instead, where "
        "updaters step by the scene's true time and a play's first and last frames may differ from Manim's by one. "
        "Give Scene(frame_clock=\"exact\") to choose that clock and drop this warning"),
        FrameClockWarning, file, line)
    try:
        return hand_over()
    except BaseException:
        scene.frame_clock = "manim"  # a refusal on the exact clock leaves the scene as it was given
        raise


def _the_clock_refusal(e: BaseException) -> bool:
    """Whether `e` is the refusal of updaters under Manim's clock, raised where it is made."""
    from palladion.animation import updaters

    if not isinstance(e, updaters.UpdaterRefused):
        return False
    code = updaters._refuse_frame_clock.__code__
    tb = e.__traceback__
    while tb is not None:
        if tb.tb_frame.f_code is code:
            return True
        tb = tb.tb_next
    return False


def _frozen_waits(scene) -> bool:
    """Whether a play holds a `Wait` that gives `frozen_frame=`, which the exact clock refuses."""
    from .animation import Wait

    stack = list(scene._plays)
    while stack:
        it = stack.pop()
        if isinstance(it, Wait) and it.frozen_frame is not None:
            return True
        stack.extend(getattr(it, "items", ()))
        stack.extend(getattr(it, "animations", ()))
    return False
