"""Every route to a `Transform`'s source after it waits for V3's lens (C3 AD15; V5).

After `Transform(a, b)` a member of `a`'s family stands for its results, and what an item
or a live read reaches through it is V3's per-item table's to answer (`palladion.morph.lens`).
Until the lens lands, each route stops at a seam (`lens.WaitsForLens`) rather than build on
`a` as authored: every class of the vocabulary on the source after the play, in another
place than its subject, and every live read of it. Each test states what the lens turns
green: the scene builds (`transform_lens.pending`, a strict expected failure raised by the
seam and nothing else).

The classes swept are the vocabulary's (`palladion.vocabulary`), so a class added later is
swept: one with no entry below, whose constructor does not take the subject alone, fails
here until it has one."""

from __future__ import annotations

import inspect

import pytest

import palladion.vocabulary as V
from palladion.timeline import Scene, Sequential
from palladion.timeline.animation import Item

from .transform_lens import pending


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
# None: the class names no mobject (nothing to sweep). A group or a wrapper holds an item on `x`.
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


def _built(make) -> None:
    """Builds Transform(a, Circle()) then `make(a)` (what is added, the items after it)."""
    from palladion import Circle, Square
    from palladion.morph import Transform

    a = Square()
    _MADE.clear()
    adds, after = make(a)
    _scene(Transform(a, Circle()), *after, adds=[a, *adds, *_MADE]).to_wire()


def _swept(table: dict, names: list) -> list:
    """The classes of `names` that name `x` in `table`'s place, each waiting for the lens's
    answer to what its handles stand for at it (`lens.stands_for`)."""
    out = []
    for name in names:
        try:
            made = _make(table, name, _sub())
        except TypeError as e:
            raise AssertionError(f"{name} takes more than its subject: give it an entry in SUBJECT ({e})") from None
        if made is not None:
            out.append(pytest.param(name, id=name, marks=pending("stands_for")))
    return out


@pytest.mark.parametrize("name", _swept(SUBJECT, _classes()))
def test_each_class_on_the_source_after_a_transform_builds(name) -> None:
    _built(lambda x: ([], [_make(SUBJECT, name, x)]))


@pytest.mark.parametrize("name", _swept(OTHER, sorted(OTHER)))
def test_each_class_naming_the_source_in_another_place_builds(name) -> None:
    _built(lambda x: ([], [OTHER[name](x)]))


# The live reads made by a node's own base, which reads at every instant (`lens.reads`); the
# others are made by an item after the play, which waits for what its handles stand for.
LIVE_NODES = {"a follow (always)", "a live read in a base"}


@pytest.mark.parametrize("name", [pytest.param(n, id=n, marks=pending("reads" if n in LIVE_NODES else "stands_for"))
                                  for n in sorted(LIVE)])
def test_each_live_read_of_the_source_builds(name) -> None:
    _built(LIVE[name])


@pytest.mark.parametrize("target, kw", [
    pytest.param("group", {}, id="a result of several pairs", marks=pending("stands_for")),
    pytest.param("one", {"lag_ratio": 0.5}, id="lagged", marks=pending("stands_for"))])
def test_an_indicate_of_a_result_of_several_pairs_or_with_a_lag_builds(target, kw) -> None:
    from palladion import Circle, Square, Triangle, VGroup
    from palladion.morph import Transform

    a = Square()
    b = VGroup(Triangle(), Circle()) if target == "group" else Triangle()
    _scene(Transform(a, b), V.Indicate(a, **kw), adds=[a]).to_wire()
