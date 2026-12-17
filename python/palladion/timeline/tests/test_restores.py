"""The closed list of removers whose Manim clean-up restores their object (`restores.py`),
pinned to the pinned release's lines (Manim CE 0.20.1, `manim/animation/`), and held to
every SDK class that can take an object off."""

from __future__ import annotations

import palladion
import palladion.tex
from palladion.animation._base import ManimAnimation
from palladion.mobject.animate import AnimationBuilder
from palladion.timeline import restores as R
from palladion.timeline.composition import AnimationGroup

_LOADED = (palladion, palladion.tex)  # every SDK class imported, so the walk below finds it

# The release's `clean_up_from_scene` that restores, by class, with its lines (read on
# palladion-cpu in the pinned environment): what each restoring entry must cite.
CE_RESTORES = {
    "palladion.animation.fading:FadeOut": "fading.py:190-192",  # super(), then self.interpolate(0)
    "palladion.animation.indication:ShowPassingFlash": "indication.py:322-325",  # pointwise_become_partial(start, 0, 1)
    "palladion.morph.fade:FadeTransform": "transform.py:887-891",  # self.mobject[0].restore()
    "palladion.morph.matching:TransformMatchingShapes": "transform_matching_parts.py:155-161",  # anim.interpolate(0)
}

# SDK classes on no list, each with why it needs none: an abstract base never played as
# itself, or a class whose `removes()` is always empty (it takes nothing off).
UNLISTED = {
    "ManimAnimation": "base", "Recorded": "base", "_Fade": "base of FadeIn and FadeOut", "_Turn": "base",
    "Do": "removes nothing", "_UpdaterItem": "removes nothing", "_AddUpdater": "removes nothing",
    "_RemoveUpdater": "removes nothing", "_ClearUpdaters": "removes nothing", "_SuspendUpdating": "removes nothing",
    "_ResumeUpdating": "removes nothing",
    # the updater items under their public names (updaters.py renames each class to it)
    "AddUpdater": "removes nothing", "RemoveUpdater": "removes nothing", "ClearUpdaters": "removes nothing",
    "SuspendUpdating": "removes nothing", "ResumeUpdating": "removes nothing",
}


def test_the_restoring_list_is_the_releases_restoring_clean_ups() -> None:
    """Exactly the four classes whose clean-up in the release restores state, each citing
    its lines; ChangeSpeed delegates to its held animation (speedmodifier.py:292-293)."""
    assert {e.sdk: e.clean_up.split(": ", 1)[0] for e in R.RESTORING} == CE_RESTORES
    assert [e.sdk for e in R.DELEGATING] == ["palladion.animation.speedmodifier:ChangeSpeed"]
    assert R.DELEGATING[0].clean_up.startswith("speedmodifier.py:292-293")
    for e in R.RESTORE_FREE:
        assert e.clean_up.startswith(("animation.py:229-242", "transform.py:218-221", "animation.py:715")), e


def _sdk_classes() -> list:
    seen, stack = [], [ManimAnimation, AnimationBuilder]
    while stack:
        c = stack.pop()
        if c in seen:
            continue
        seen.append(c)
        stack.extend(c.__subclasses__())
    return [c for c in seen if c.__module__.startswith("palladion.") and ".tests" not in c.__module__
            and not issubclass(c, AnimationGroup)]


def test_every_sdk_class_that_can_take_an_object_off_is_classified_by_an_entry_naming_it() -> None:
    """Every SDK animation class other than a group resolves to the entry that names it (the
    entry's own class, or one it lists as reviewed): a new class fails here until its
    release class's clean-up is read, rather than inheriting a classification unread."""
    unread = []
    for c in _sdk_classes():
        kind, e = R.entry_of_class(c)
        if kind == "unlisted":
            if c.__name__ not in UNLISTED:
                unread.append(f"{c.__module__}.{c.__name__}: on no list")
            continue
        if e.sdk.split(":")[1] != c.__name__ and c.__name__ not in e.covers:
            unread.append(f"{c.__module__}.{c.__name__}: under {e.sdk} unreviewed")
    assert not unread, unread


def test_a_class_on_no_list_is_taken_as_restoring_and_change_speed_as_its_held_animation() -> None:
    import palladion as P
    from palladion.animation import ChangeSpeed

    class Mine(ManimAnimation):
        pass

    a = P.Square()
    assert R.restores(Mine(a, remover=True))
    assert R.restores(P.FadeOut(a)) and not R.restores(P.Rotate(a, angle=1.0, remover=True))
    assert R.restores(ChangeSpeed(P.FadeOut(a), {0.5: 2}))
    assert not R.restores(ChangeSpeed(P.FadeIn(a), {0.5: 2}))


# The pinned release's row for ChangeSpeed (palladion-cpu, the pinned environment, 30 fps, recorded
# 2026-12-17): `Succession(ChangeSpeed(FadeOut(a), speedinfo={0.5: 2}), Wait(1))`, then a static wait,
# or `Add(a)` first. ChangeSpeed's own `is_remover()` is False, yet its clean-up, the held FadeOut's,
# takes `a` off at the play's end and leaves it whole: an Add after the play shows it at opacity 1.
CE_CHANGESPEED_ROW = {
    "CS_succession_gap": {"frames": 48, "a drawn after the play": False, "a's stroke opacity after": 1.0},
    "CS_succession_gap_add": {"frames": 48, "a drawn after the play": True, "a's stroke opacity after": 1.0},
}


def test_change_speed_takes_its_held_animations_clean_up_as_the_recorded_row_shows() -> None:
    """The row above: the release removes and restores through the held FadeOut, so
    ChangeSpeed delegates (its held animation's class decides), and a ChangeSpeed over a
    FadeOut is restoring while one over a FadeIn is not."""
    import palladion as P
    from palladion.animation import ChangeSpeed

    assert not CE_CHANGESPEED_ROW["CS_succession_gap"]["a drawn after the play"]
    assert CE_CHANGESPEED_ROW["CS_succession_gap_add"]["a's stroke opacity after"] == 1.0
    a = P.Square()
    assert R.entry_of(ChangeSpeed(P.FadeOut(a), {0.5: 2}))[0] == "delegating"
    assert R.restores(ChangeSpeed(P.FadeOut(a), {0.5: 2}))
    assert not R.restores(ChangeSpeed(P.FadeIn(a), {0.5: 2}))
