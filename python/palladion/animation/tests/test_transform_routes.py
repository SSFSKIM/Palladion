"""Every route to a `Transform`'s source after it, closed by default (C3 AD15; V5).

Until the per-item lens (V3's table) a member of the source's family, after the
transform, stands for its results, and only uses the goldens cover read them: a later
`Transform` that takes the source as its source, a plain `FadeOut` of it, and an
`Indicate` of a result of one pair (`test_transform_chain.py`). Every other route is
refused by one text, naming the use and `ReplacementTransform(a, b)` with `b` named
afterwards as the form to write, and that
remedy, applied as worded, builds.

The classes swept are the vocabulary's (`palladion.vocabulary`), so a class added later is
swept: one with no entry below, whose constructor does not take the subject alone, fails
here until it has one."""

from __future__ import annotations

import inspect

import pytest

import palladion.vocabulary as V
from palladion.timeline import Scene, Sequential
from palladion.timeline.animation import Item

ALLOWED = {"FadeOut", "Indicate", "Transform"}
# Classes that copy their subject when they are constructed and never name it again: what
# they draw is the subject as authored, the coverage row's named difference for each (a
# change the timeline makes before them is not in the copies), so they reach no result.
COPIES = {"Broadcast", "ShowPassingFlashWithThinningStrokeWidth"}
REFUSED = (r"after Transform at .*: from then on .* stands for that Transform's results, and until the per-item lens "
           r"\(C3 AD15, V3's table\) only a later Transform of it, a plain FadeOut of it and an Indicate of a result "
           r"of one pair read them\. Write ReplacementTransform\(a, b\) for the morph and name b afterwards")


def _scene(*items, adds=()) -> Scene:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene


def _classes() -> list[str]:
    from palladion.morph import Transform

    names = [n for n in V.__all__ if inspect.isclass(getattr(V, n)) and issubclass(getattr(V, n), Item)]
    assert Transform not in [getattr(V, n) for n in names] or "Transform" in names
    return [*names, "Transform"]


def _cls(name):
    from palladion.morph import Transform

    return Transform if name == "Transform" else getattr(V, name)


_MADE: list = []  # the other shapes a case makes, put on the scene beside the source


def _sub():
    from palladion import Square

    _MADE.append(m := Square(0.4))
    return m


# The item each class builds on `x` as its subject, where the class does not take it alone.
# None: the class names no mobject (nothing to sweep). A group or wrapper holds an item on
# `x` that is not allowed (`ScaleInPlace`), or a FadeOut where it is no longer plain inside it.
SUBJECT = {
    "Wait": None,
    "Hold": None,
    "Sequential": lambda x: Sequential(V.ScaleInPlace(x, 2.0)),
    "Parallel": lambda x: V.Parallel(V.ScaleInPlace(x, 2.0)),
    "AnimationGroup": lambda x: V.AnimationGroup(V.FadeOut(x)),
    "LaggedStart": lambda x: V.LaggedStart(V.FadeOut(x), V.Indicate(_sub())),
    "LaggedStartMap": lambda x: V.LaggedStartMap(V.Indicate, V.VGroup(x)),  # a lagged group's member
    "Succession": lambda x: V.Succession(V.ScaleInPlace(x, 2.0)),
    "ChangeSpeed": lambda x: V.ChangeSpeed(V.FadeOut(x), {0.0: 1.0, 1.0: 2.0}),
    "SpringTo": lambda x: V.SpringTo(x, (1.0, 0.0, 0.0), stiffness=100.0, damping=10.0),
    "GrowFromPoint": lambda x: V.GrowFromPoint(x, (1.0, 0.0, 0.0)),
    "GrowFromEdge": lambda x: V.GrowFromEdge(x, V.UP),
    "FadeToColor": lambda x: V.FadeToColor(x, V.RED),
    "ScaleInPlace": lambda x: V.ScaleInPlace(x, 2.0),
    "CyclicReplace": lambda x: V.CyclicReplace(x, _sub()),
    "Swap": lambda x: V.Swap(x, _sub()),
    "Flash": lambda x: V.Flash(x),
    "MoveAlongPath": lambda x: V.MoveAlongPath(x, V.Line(V.LEFT, V.RIGHT)),
    "ReplacementTransform": lambda x: V.ReplacementTransform(x, _sub()),
    "Homotopy": lambda x: V.Homotopy(lambda px, py, pz, t: (px + t, py, pz), x),
    "ComplexHomotopy": lambda x: V.ComplexHomotopy(lambda z, t: z + t, x),
    "SmoothedVectorizedHomotopy": lambda x: V.SmoothedVectorizedHomotopy(lambda px, py, pz, t: (px + t, py, pz), x),
    "ApplyPointwiseFunction": lambda x: V.ApplyPointwiseFunction(lambda p: 2 * p, x),
    "ApplyPointwiseFunctionToCenter": lambda x: V.ApplyPointwiseFunctionToCenter(lambda p: p + 1, x),
    "ApplyComplexFunction": lambda x: V.ApplyComplexFunction(lambda z: 2 * z, x),
    "ApplyMatrix": lambda x: V.ApplyMatrix([[1.0, 0.5], [0.0, 1.0]], x),
    "MatrixTransform": lambda x: V.MatrixTransform([[1.0, 0.5], [0.0, 1.0]], x),
    "PhaseFlow": lambda x: V.PhaseFlow(lambda p: p, x),
    "TransformFromCopy": lambda x: V.TransformFromCopy(x, _sub()),
    "ClockwiseTransform": lambda x: V.ClockwiseTransform(x, _sub()),
    "CounterclockwiseTransform": lambda x: V.CounterclockwiseTransform(x, _sub()),
    "FadeTransform": lambda x: V.FadeTransform(x, _sub()),
    "FadeTransformPieces": lambda x: V.FadeTransformPieces(x, _sub()),
    "TransformMatchingShapes": lambda x: V.TransformMatchingShapes(x, _sub()),
    "Transform": lambda x: _cls("Transform")(x, _sub()),
}
# The item each class builds with `x` in a place other than its subject (its target, a
# path, a point or a shape it reads), where it takes one.
OTHER = {
    "FadeIn": lambda x: V.FadeIn(_sub(), target_position=x),
    "FadeOut": lambda x: V.FadeOut(_sub(), target_position=x),
    "GrowFromPoint": lambda x: V.GrowFromPoint(_sub(), x),
    "CyclicReplace": lambda x: V.CyclicReplace(_sub(), x),
    "Swap": lambda x: V.Swap(_sub(), x),
    "MoveAlongPath": lambda x: V.MoveAlongPath(_sub(), x),
    "FocusOn": lambda x: V.FocusOn(x),
    "Flash": lambda x: V.Flash(x),
    "ReplacementTransform": lambda x: V.ReplacementTransform(_sub(), x),
    "TransformFromCopy": lambda x: V.TransformFromCopy(_sub(), x),
    "ClockwiseTransform": lambda x: V.ClockwiseTransform(_sub(), x),
    "CounterclockwiseTransform": lambda x: V.CounterclockwiseTransform(_sub(), x),
    "FadeTransform": lambda x: V.FadeTransform(_sub(), x),
    "FadeTransformPieces": lambda x: V.FadeTransformPieces(_sub(), x),
    "TransformMatchingShapes": lambda x: V.TransformMatchingShapes(_sub(), x),
    "Transform": lambda x: _cls("Transform")(_sub(), x),
}
# The live-read forms: (name, a function of `x` making (what is added beside it, the items
# after the transform)).
LIVE = {
    "a follow (always)": lambda x: ([(d := V.Dot()).always.next_to(x, V.UP) and d], []),
    "a live read in a base": lambda x: ([V.Dot().move_to(x.live.get_center())], []),
    "a live read in a later clip": lambda x: ([d := V.Dot()], [d.animate.move_to(x.live.get_center())]),
    "an .animate chain placed by it": lambda x: ([d := V.Dot()], [d.animate.next_to(x, V.UP)]),
    "a collection built earlier": lambda x: ([c := _sub()], [V.Indicate(V.VGroup(x, c))]),
    "a SpringTo toward its live centre": lambda x: ([d := V.Dot()], [V.SpringTo(d, x.live.get_center(),
                                                                                  stiffness=100.0, damping=10.0)]),
}


def _make(table: dict, name: str, x):
    if name in table:
        f = table[name]
        return None if f is None else f(x)
    return _cls(name)(x)


def _outcome(make):
    """Builds Transform(a, Circle()) then `make(a)` (items after it, and what is added),
    and the remedy, ReplacementTransform(a, b) then `make(b)`; returns
    ("built" | the refusal's message, the remedy's error or None)."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.morph import Transform

    a = Square()
    _MADE.clear()
    adds, after = make(a)
    try:
        _scene(Transform(a, Circle()), *after, adds=[a, *adds, *_MADE]).to_wire()
        got = "built"
    except NotImplementedError as e:
        got = str(e)
    a, b = Square(), Circle()
    _MADE.clear()
    adds, after = make(b)
    try:
        _scene(ReplacementTransform(a, b), *after, adds=[a, *adds, *_MADE]).to_wire()
        remedy = None
    except Exception as e:  # noqa: BLE001 (reported by the assertion)
        remedy = f"{type(e).__name__}: {e}"
    return got, remedy


def _check(name: str, got: str, remedy, allowed: bool) -> None:
    import re

    if allowed:
        assert got == "built", f"{name}: {got}"
        return
    assert got != "built", f"{name}: built, where it reaches a result the goldens do not cover"
    assert re.search(REFUSED, got, re.S), f"{name}: refused, but not by the route's refusal: {got}"
    assert remedy is None, f"{name}: the remedy, applied as worded, does not build: {remedy}"


@pytest.mark.parametrize("name", _classes())
def test_each_class_on_the_source_after_a_transform_is_allowed_or_refused_by_the_one_text(name) -> None:
    x = _sub()
    try:
        made = _make(SUBJECT, name, x)
    except TypeError as e:
        pytest.fail(f"{name} takes more than its subject: give it an entry in SUBJECT ({e})")
    if made is None:
        return
    got, remedy = _outcome(lambda x: ([], [_make(SUBJECT, name, x)]))
    _check(name, got, remedy, name in ALLOWED and name not in SUBJECT or name == "Transform" or name in COPIES)


@pytest.mark.parametrize("name", sorted(OTHER))
def test_each_class_naming_the_source_in_another_place_is_refused_by_the_one_text(name) -> None:
    got, remedy = _outcome(lambda x: ([], [OTHER[name](x)]))
    _check(f"{name} (another place)", got, remedy, False)


@pytest.mark.parametrize("name", sorted(LIVE))
def test_each_live_read_of_the_source_is_refused_by_the_one_text(name) -> None:
    got, remedy = _outcome(LIVE[name])
    _check(name, got, remedy, False)


def test_an_indicate_of_a_result_of_several_pairs_or_with_a_lag_is_refused_and_its_remedy_builds() -> None:
    """Indicate reads the result through a handle on its one Morph node (`standing.view`):
    a result of several pairs, and a lagged indication of it, stay refused by the one text."""
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.morph import Transform

    for target, kw in ((lambda: VGroup(Triangle(), Circle()), {}), (Triangle, {"lag_ratio": 0.5})):
        a = Square()
        with pytest.raises(NotImplementedError, match=REFUSED):
            _scene(Transform(a, target()), V.Indicate(a, **kw), adds=[a]).to_wire()
        a, b = Square(), target()
        _scene(ReplacementTransform(a, b), V.Indicate(b, **kw), adds=[a]).to_wire()
