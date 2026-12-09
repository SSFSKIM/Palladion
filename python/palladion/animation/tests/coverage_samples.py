"""How each animation class of this package constructs, for the coverage test of the
vocabulary (`compat/tests/test_coverage.py`, which merges `SAMPLES`): a class whose
constructor needs arguments has an entry, `name -> lambda cls: an instance`."""

from __future__ import annotations

from palladion.mobject import VMobject


def _path() -> VMobject:
    return VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])


def _one(cls):
    return cls(_path())


SAMPLES = {name: _one for name in ("Create", "FadeIn", "FadeOut", "Rotate")}
SAMPLES.update({name: _one for name in ("FocusOn", "Indicate", "Flash", "ShowPassingFlash",
                                         "ShowPassingFlashWithThinningStrokeWidth", "Wiggle", "Circumscribe", "Blink",
                                         "Broadcast")})
