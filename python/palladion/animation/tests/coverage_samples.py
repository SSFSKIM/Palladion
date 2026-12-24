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
    "Transform": lambda cls: cls(_path(), _path()),
    "ReplacementTransform": lambda cls: cls(_path(), _path()),
    "Homotopy": lambda cls: cls(lambda x, y, z, t: (x + t * y, y, z), _path()),
})
SAMPLES.update({  # M4's warps
    "ComplexHomotopy": lambda cls: cls(lambda z, t: z * (1 + t), _path()),
    "SmoothedVectorizedHomotopy": lambda cls: cls(lambda x, y, z, t: (x + t * y, y, z), _path()),
    "ApplyPointwiseFunction": lambda cls: cls(lambda p: p * 2, _path()),
    "ApplyPointwiseFunctionToCenter": lambda cls: cls(lambda p: p * 2, _path()),
    "ApplyComplexFunction": lambda cls: cls(lambda z: z * z, _path()),
    "ApplyMatrix": lambda cls: cls([[1, 1], [0, 1]], _path()),
    "MatrixTransform": lambda cls: cls([[1, 1], [0, 1]], _path()),
    "ApplyWave": _one,
})


def _typed(cls):
    from palladion.mobject import using_measure_provider
    from palladion.text import Text
    from palladion.text.tests.conftest import Letters

    with using_measure_provider(Letters()):
        return cls(Text("ab"))


SAMPLES.update({name: _typed for name in ("AddTextLetterByLetter", "RemoveTextLetterByLetter", "AddTextWordByWord",
                                          "TypeWithCursor", "UntypeWithCursor")})
SAMPLES["PhaseFlow"] = lambda cls: cls(lambda p: p * 0.5, _path())
SAMPLES.update({  # V5 M3's morphs
    "TransformFromCopy": lambda cls: cls(_path(), _path()),
    "ClockwiseTransform": lambda cls: cls(_path(), _path()),
    "CounterclockwiseTransform": lambda cls: cls(_path(), _path()),
    "FadeTransform": lambda cls: cls(_path(), _path()),
    "FadeTransformPieces": lambda cls: cls(_path(), _path()),
    "TransformMatchingShapes": lambda cls: cls(_path(), _path()),
})
