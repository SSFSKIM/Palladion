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
SAMPLES.update({name: _one for name in ("GrowFromCenter", "GrowArrow", "SpinInFromNothing", "ShrinkToCenter",
                                        "CyclicReplace", "Swap", "Add", "Rotating")})
SAMPLES.update({
    "GrowFromPoint": lambda cls: cls(_path(), (1, 0, 0)),
    "GrowFromEdge": lambda cls: cls(_path(), (0, -1, 0)),
    "FadeToColor": lambda cls: cls(_path(), "#FFFF00"),
    "ScaleInPlace": lambda cls: cls(_path(), 2),
})
SAMPLES.update({name: _one for name in ("Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn",
                                        "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne")})
SAMPLES.update({name: _one for name in ("FocusOn", "Indicate", "Flash", "ShowPassingFlash",
                                         "ShowPassingFlashWithThinningStrokeWidth", "Wiggle", "Circumscribe", "Blink",
                                         "Broadcast")})
SAMPLES["MoveAlongPath"] = lambda cls: cls(_path(), _path())


def _change_speed(cls):
    from palladion.animation import Rotate

    return cls(Rotate(_path()), {0.5: 0.5})


SAMPLES["ChangeSpeed"] = _change_speed
SAMPLES.update({  # V5's morph and warp pilots
    "ReplacementTransform": lambda cls: cls(_path(), _path()),
    "Homotopy": lambda cls: cls(lambda x, y, z, t: (x + t * y, y, z), _path()),
})
SAMPLES.update({  # V5 M3's morphs
    "TransformFromCopy": lambda cls: cls(_path(), _path()),
    "ClockwiseTransform": lambda cls: cls(_path(), _path()),
    "CounterclockwiseTransform": lambda cls: cls(_path(), _path()),
    "FadeTransform": lambda cls: cls(_path(), _path()),
    "FadeTransformPieces": lambda cls: cls(_path(), _path()),
    "TransformMatchingShapes": lambda cls: cls(_path(), _path()),
})
