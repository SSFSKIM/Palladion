"""The play form's frame clock where the scene gives none.

A scene that plays (`s.play`, `s.wait`) and gives no `frame_clock` builds on Manim's frame
clock (`Scene.__init__`), except where it holds what only the exact clock defines
(`Scene._resolve_clock`). What this build cannot yet place on Manim's clock, and the exact
clock serves (a group nested in a group, a composite outside the admitted ones, three groups
in one play, an updater until V5's lift), is refused there with the exact clock as its
remedy: the author's one move, marked `clock_only`. Where the play form chose the clock, any
refusal on Manim's clock, marked or not, has the scene compiled again on the exact one, where
it builds with a named warning (FRAME_CLOCK_FALLBACK), decided at the hand-over: a scene of
the play form never builds less than it does with `frame_clock="exact"`. A scene that gives `frame_clock="manim"` is refused as before. A wait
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


# The refusals the play form does not fall back from, binding (C3, main's ruling): each guards
# a divergence beyond timing, where the exact clock draws the scene visibly otherwise than
# Manim, so the warning's promise of a frame would be wrong; the exact clock refuses the same
# shape by name, with the same text. An entry is added only with that ruling, and a test pins
# this list's contents.
NO_FALLBACK = {
    "cowrite": "two animations on one object in one play: the exact clock composes both, while Manim's "
               "second begins from the first's copy, so it shows one of them or the object collapsed",
}


def no_fallback(e: BaseException, kind: str) -> BaseException:
    """Marks `e` with `kind`, an entry of `NO_FALLBACK`: the play form does not fall back from it."""
    if kind not in NO_FALLBACK:
        raise ValueError(f"internal: no_fallback({kind!r}) is not an entry of NO_FALLBACK, which is binding")
    e.no_fallback = kind
    return e


def _refusal(e: BaseException) -> bool:
    """Whether `e` is the SDK's refusal, which the play form falls back from: a diagnostic, a
    lowering's NotImplementedError, or one marked `clock_only`; never a bare TypeError or
    ValueError, which may be a fault of the path on Manim's clock and surfaces."""
    from palladion.ir.diagnostics import DiagnosticError

    if getattr(e, "no_fallback", None):
        return False
    # A diagnostic first: a named refusal may keep TypeError or ValueError as a second base
    # for older `except`s (B3's SuccessionClockRefused, NeverOnScreen), and is still a refusal.
    return isinstance(e, (DiagnosticError, NotImplementedError)) or bool(getattr(e, "clock_only", False))


def handed_over(scene, hand_over):
    """`hand_over()` (the scene's hand-over and compile), on the exact clock where the scene
    plays, gives no frame clock, and Manim's clock refuses it: any refusal, marked
    `clock_only` or not, so a scene of the play form never builds less than it does with
    `frame_clock="exact"` (C3's binding rule for the play form). Where the exact clock
    refuses it too, that refusal is raised, noting Manim's first. The warnings of the try on
    Manim's clock are given only where it builds."""
    if scene._clock_given or not scene._plays or scene.frame_clock != "manim":
        return hand_over()
    with warnings.catch_warnings(record=True) as said_there:
        warnings.simplefilter("always")
        try:
            out = hand_over()
        except Exception as e:  # noqa: BLE001 - a refusal is taken (`_refusal`), anything else raised again
            if not _refusal(e):
                for w in said_there:
                    warnings.warn_explicit(w.message, w.category, w.filename, w.lineno)
                raise
            refused = e
        else:
            refused = None
    if refused is None:
        for w in said_there:  # the try on Manim's clock built: its warnings, as given
            warnings.warn_explicit(w.message, w.category, w.filename, w.lineno)
        return out
    frozen = _frozen_waits(scene)
    if frozen:
        _name_frozen(refused, frozen)
        raise refused
    said = str(refused)
    for cut in _REMEDIES:
        said = said.split(cut, 1)[0]
    scene.frame_clock = "exact"  # a failed compile changed nothing (`Scene._handed_over`)
    try:
        out = hand_over()
    except Exception as e:  # not a bake's record leaving the compile (`bake.record`), which keeps the clock it ran on
        scene.frame_clock = "manim"  # a refusal on the exact clock leaves the scene as it was given
        if _refusal(e) or isinstance(e, (TypeError, ValueError)):
            e.add_note(f"This scene plays and gives no frame_clock: on Manim's frame clock it was refused first "
                       f"({said.rstrip('.:; ')}), and on the exact clock, where it was tried next, as above.")
        raise
    file, line = scene._plays[0]._play_site
    warnings.warn_explicit(FrameClockWarning(
        f"this scene plays (s.play, s.wait) and gives no frame_clock, so it builds on Manim's frame clock, where "
        f"this build cannot yet place what it holds ({said.rstrip('.:; ')}); it builds on the exact clock instead, "
        "where a play's first and last frames may differ from Manim's by one, motion can lead or trail Manim by up "
        "to a frame within a play, and updaters step by the scene's true time. Give Scene(frame_clock=\"exact\") to "
        "choose that clock and drop this warning"),
        FrameClockWarning, file, line)
    return out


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
