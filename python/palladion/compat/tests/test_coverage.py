"""C3's coverage, row by row (parent-level acceptance item 1), generated from the table.

Every row of `palladion.compat.table` is C3's entry or supporting name of the coverage
classification at a place it is written (`compat/regen.py`), and is checked:

- `construct`: a `same` or `better` class, importable under its counterpart name, constructs;
- `call` / `name`: a rate function is called, a supporting name is importable;
- `has`: a `same` method or attribute is at its receiver;
- `raise` / `bare` / `covered`: a `general` name raises MANIM_IDIOM where it is written,
  at the author's line and naming its form;
- `hook`: a Manim hook an author's subclass relies on raises where the subclass is used;
- `kept`: a `general` name the SDK keeps for its counterpart is there and does not raise.

So the classification and the SDK cannot drift. A row is pending only on its declared
condition: its child is in `PENDING` and the place it is written (the name, the class or
the attribute) does not exist yet; it is then reported `xfailed`, naming the child and
what is missing. Once the place exists, the row is checked in full: a class whose
constructor needs arguments needs a `SAMPLES` entry. A child that lands leaves `PENDING`.
`run` is the package's own entry point, outside the vocabulary.
"""

from __future__ import annotations

import inspect

import numpy as np
import pytest

import palladion
from palladion.compat.missing import MISSING
from palladion.compat.table import ROWS
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import RecordedBoxes, VMobject, using_measure_provider
from palladion.timeline import Animation, Scene, Wait

# The children whose rows are not all built: a row of theirs whose place is missing is pending.
PENDING = {"C2+C5", "V3-marks", "V5", "V6", "V7", "V8", "V9"}


def _measured(make):
    """`make` run with recorded ink boxes: a typeset label measures at construction, nothing else should."""
    def run(*args):
        with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
            return make(*args)
    return run


def _structured(make):
    """`make` run under a provider that also answers a source's structure, as one inked
    item: a class placed (`Title`) or split into items (`BulletedList`) at construction
    asks for it."""
    from palladion.tex.structure import Item, RecordedStructure, Structure

    class OneItem(RecordedStructure):
        def structure(self, request):
            return Structure((Item((0, len(request.source.encode())), None, (0.0, 0.0, 1.0, 1.0)),))

    def run(*args):
        with using_measure_provider(OneItem({})):
            return make(*args)
    return run


def _grouped(make):
    """`make` run under a provider that answers a source's structure as one inked item per
    top-level brace group (each a character's): a number that follows a value names each
    candidate of its composed source as an item of its own (V6 M2)."""
    from palladion.tex.structure import Item, RecordedStructure, Structure

    class PerGroup(RecordedStructure):
        def structure(self, request):
            src, items, depth, start = request.source.encode(), [], 0, 0
            for i, b in enumerate(src):
                if b == ord("{"):
                    depth += 1
                    start = i + 1 if depth == 1 else start
                elif b == ord("}"):
                    depth -= 1
                    if depth == 0:
                        x = float(len(items))
                        items.append(Item((start, i), None, (x, 0.0, x + 0.5, 1.0), origin=(x, 0.0)))
            return Structure(tuple(items) or (Item((0, len(src)), None, (0.0, 0.0, 1.0, 1.0)),))

    def run(*args):
        with using_measure_provider(PerGroup({})):
            return make(*args)
    return run


def _arrow_tip(cls):
    """Manim's ArrowTip is an abstract base: it refuses construction, and its concrete tip constructs."""
    tip = palladion.ArrowTriangleTip
    assert cls is not tip and issubclass(tip, cls), cls
    with pytest.raises(NotImplementedError):
        cls()
    return tip()


# How a counterpart constructs (or a function is called), where it needs arguments.
SAMPLES = {
    "FadeIn": lambda cls: cls(VMobject()),
    "LaggedStartMap": lambda cls: cls(palladion.FadeIn, palladion.VGroup(_path(), _path())),
    "TracedPath": lambda cls: cls(_path()),
    "MathTex": lambda cls: cls("x"),
    "TransformMatchingTex": lambda cls: cls(palladion.MathTex("x"), palladion.MathTex("2x")),
    "SingleStringMathTex": lambda cls: cls("x"),
    "MarkupText": lambda cls: cls("a <b>b</b>"),
    "Paragraph": lambda cls: cls("a", "b"),
    "Code": _grouped(lambda cls: cls(code_string="a = 1", language="python")),
    "Tex": lambda cls: cls("x"),
    "Title": _structured(lambda cls: cls("x")),
    "BulletedList": _structured(lambda cls: cls("x")),
    # V6's numbers: digits are parts, so one digit (one item) each
    "DecimalNumber": _structured(lambda cls: cls(0, num_decimal_places=0)),
    "Integer": _structured(lambda cls: cls(0)),
    "Variable": _grouped(lambda cls: cls(0, "x", var_type=palladion.Integer)),
    "ChangingDecimal": _grouped(lambda cls: cls(palladion.Integer(0), lambda a: a)),
    "ChangeDecimalToValue": _grouped(lambda cls: cls(palladion.Integer(0), 5)),
    "CurvesAsSubmobjects": lambda cls: cls(VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])),
    "BarChart": _measured(lambda cls: cls([1, 2], bar_names=["a", "b"])),
    # V6's matrices, tables and brace labels
    "Matrix": _measured(lambda cls: cls([["a", "b"], ["c", "d"]])),
    "DecimalMatrix": _structured(lambda cls: cls([[0]], element_to_mobject_config={"num_decimal_places": 0})),
    "IntegerMatrix": _structured(lambda cls: cls([[0]])),
    "MobjectMatrix": _measured(lambda cls: cls([[_path()]])),
    "Table": _measured(lambda cls: cls([["a", "b"]], row_labels=[palladion.Text("r")],
                                       col_labels=[palladion.Text("x"), palladion.Text("y")])),
    "MathTable": _measured(lambda cls: cls([["a"]])),
    "MobjectTable": lambda cls: cls([[_path()]]),
    "IntegerTable": _structured(lambda cls: cls([[0]])),
    "DecimalTable": _structured(lambda cls: cls([[0]], element_to_mobject_config={"num_decimal_places": 0})),
    "BraceLabel": _measured(lambda cls: cls(_path(), "x")),
    "BraceText": _measured(lambda cls: cls(_path(), "x")),
    # V4's geometry
    "ArcBetweenPoints": lambda cls: cls((0, 0, 0), (1, 0, 0)),
    "TangentialArc": lambda cls: cls(palladion.Line((0, 0, 0), (2, 0, 0)), palladion.Line((0, 0, 0), (0, 2, 0)),
                                     radius=0.5),
    "LabeledDot": _measured(lambda cls: cls("x")),
    "CubicBezier": lambda cls: cls((0, 0, 0), (0, 1, 0), (1, 1, 0), (1, 0, 0)),
    "CurvedArrow": lambda cls: cls((0, 0, 0), (2, 0, 0)),
    "CurvedDoubleArrow": lambda cls: cls((0, 0, 0), (2, 0, 0)),
    "Label": _measured(lambda cls: cls("x")),
    "LabeledLine": _measured(lambda cls: cls("x")),
    "LabeledArrow": _measured(lambda cls: cls("x")),
    "LabeledPolygram": _measured(lambda cls: cls([(0, 0, 0), (2, 0, 0), (2, 2, 0), (0, 2, 0)], label="x")),
    "TangentLine": lambda cls: cls(palladion.Circle(), 0.25),
    "Angle": lambda cls: cls(palladion.Line((0, 0, 0), (2, 0, 0)), palladion.Line((0, 0, 0), (0, 2, 0))),
    "RightAngle": lambda cls: cls(palladion.Line((0, 0, 0), (2, 0, 0)), palladion.Line((0, 0, 0), (0, 2, 0))),
    "Polygon": lambda cls: cls((0, 0, 0), (1, 0, 0), (0, 1, 0)),
    "RegularPolygram": lambda cls: cls(5),
    "Cutout": lambda cls: cls(palladion.Square(2), palladion.Circle(radius=0.5)),
    "ConvexHull": lambda cls: cls((0, 0, 0), (1, 0, 0), (0, 1, 0), (0.2, 0.2, 0), (1, 1, 0)),
    "Underline": lambda cls: cls(_path()),
    "Brace": lambda cls: cls(_path()),
    "ArrowTip": _arrow_tip,
    "BraceBetweenPoints": lambda cls: cls((0, 0, 0), (2, 0, 0)),
    "DashedVMobject": lambda cls: cls(_path()),
    # V7's curves
    "FunctionGraph": lambda cls: cls(lambda x: x * x),
    "ArrowVectorField": lambda cls: cls(lambda p: (-p[1], p[0]), x_range=(0, 1), y_range=(0, 1)),
    "VectorField": lambda cls: cls(lambda p: (p[0], -p[1]), x_range=(0, 1), y_range=(0, 1)),
    "StreamLines": lambda cls: cls(lambda p: (1, 0), x_range=(0, 1), y_range=(0, 1)),
    "AnimatedBoundary": lambda cls: cls(_path()),
    "ParametricFunction": lambda cls: cls(lambda t: (t, t * t, 0.0)),
    "ImplicitFunction": lambda cls: cls(lambda x, y: x * x + y * y - 4, max_quads=200),
    "squish_rate_func": lambda f: f(palladion.smooth)(0.5),
    "not_quite_there": lambda f: f(palladion.smooth)(0.5),
}

_MISSING = object()


def _path() -> VMobject:
    return VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])


def _family() -> VMobject:
    """A path with two member paths: what the `group` family's methods act on."""
    return _path().add(_path().shift((0, 2, 0)), _path().shift((2, 0, 0)))


def _scene_replace(method):
    a = _path()
    method.__self__.add(a)
    method(a, _path())


# A sample argument for a method's required parameter, by its name (a `call` row calls
# its method with these; a parameter with a default is left out).
_P, _Q = (2.0, 1.0, 0.0), (3.0, 2.0, 0.0)
ARGUMENTS = {
    "sound_file": lambda: "pop.wav",
    **dict.fromkeys(["mobject", "old_mobject", "new_mobject", "point_or_mobject", "mobject_or_point", "vmobject",
                     "vectorized_mobject", "new_submob"], _path),
    **dict.fromkeys(["value", "width", "height", "depth", "x", "y", "z", "factor", "scale_factor"], lambda: 2.0),
    **dict.fromkeys(["point", "anchor", "handle", "handle1", "start", "p0"], lambda: np.array(_P)),
    **dict.fromkeys(["handle2", "end", "p1"], lambda: np.array(_Q)),
    **dict.fromkeys(["count", "n", "n_rows", "n_cols", "z_index_value"], lambda: 2),
    "direction": lambda: np.array((1.0, 0.0, 0.0)), "points": lambda: [(0, 0, 0), (1, 0, 0), (1, 1, 0)],
    "d_value": lambda: 1.0, "rate_func": lambda: palladion.linear, "angle": lambda: 0.3, "dim": lambda: 0, "alpha": lambda: 0.5, "a": lambda: 0.2, "b": lambda: 0.7,
    "opacity": lambda: 0.5, "color": lambda: palladion.RED, "index": lambda: 0, "cap_style": lambda: "round",
    "function": lambda: (lambda p: p), "matrix": lambda: np.identity(3),
    # A TeX string the sample equation does not hold: the call finds nothing, as Manim's
    # does, and asks no measure provider for structure (this file sets none).
    "tex": lambda: "y", "texs_to_color_map": lambda: {"y": palladion.RED},
    "length": lambda: 2.0, "mob": _path,
    **dict.fromkeys(["A", "p1"], lambda: np.array((1.0, 0.0, 0.0))),
    **dict.fromkeys(["B", "p2"], lambda: np.array((0.0, 0.0, 0.0))),
    **dict.fromkeys(["C", "p3"], lambda: np.array((0.0, 1.0, 0.0))),
}
# A method whose samples by parameter name do not fit it, by receiver and name.
CALLS = {
    "Mobject.apply_complex_function": lambda m: m(lambda z: z * (1 + 0.5j)),
    "Mobject.shift": lambda m: m(np.array((1.0, 0.0, 0.0))),
    "Mobject.set_points": lambda m: m([(0, 0), (1, 0), (1, 1), (0, 1)]),
    "Mobject.append_points": lambda m: m([(0, 0), (1, 0), (1, 1), (0, 1)]),
    "Mobject.set_color_by_gradient": lambda m: m(palladion.RED, palladion.BLUE),
    "Mobject.set_submobject_colors_by_gradient": lambda m: m(palladion.RED, palladion.BLUE),
    "Mobject.proportion_from_point": lambda m: m(np.array((1.0, 0.5, 0.0))),
    "Scene.replace": _scene_replace,
    "Scene.play": lambda m: m(palladion.Wait(1)),  # Manim's play of no animations raises, as here
    "class:MathTex.index_of_part": lambda m: m(m.__self__[0]),
    "class:Line.position_tip": lambda m: m(palladion.ArrowTriangleTip()),
    "class:Brace.get_tex": _measured(lambda m: m("x")),
    "class:Line.get_tip": lambda m: (m.__self__.add_tip(), m()),  # Manim's: a line without a tip has none
    "class:DecimalNumber.set_value": _structured(lambda m: m(0)),
    "class:BraceLabel.change_label": _measured(lambda m: m("y")),
    "class:Brace.get_text": _measured(lambda m: m("x")),
    "class:Table.create": _structured(lambda m: m()),  # its labels are written letter by letter
    "class:Vector.coordinate_label": _measured(lambda m: m()),
    "class:DecimalNumber.increment_value": _structured(lambda m: m(0)),
    # V7's coordinate systems
    "class:NumberLine.n2p": lambda m: m(1.5),
    "class:NumberLine.number_to_point": lambda m: m(1.5),
    "class:Axes.coords_to_point": lambda m: m(1.0, 2.0),
    "class:Axes.get_axis_labels": _measured(lambda m: m()),
    "class:ThreeDAxes.get_axis_labels": _measured(lambda m: m()),
    "class:ThreeDAxes.get_y_axis_label": _measured(lambda m: m("y")),
    "class:ThreeDAxes.get_z_axis_label": _measured(lambda m: m("z")),
    "class:PolarPlane.add_coordinates": _measured(lambda m: m()),
    "class:NumberLine.add_numbers": _measured(lambda m: m()),
    "class:NumberLine.add_labels": _measured(lambda m: m({1.0: palladion.MathTex("x")})),
    "class:NumberLine.get_labels": _measured(lambda m: m()),
    "class:NumberLine.get_number_mobject": _measured(lambda m: m(2.0)),
    "class:PolarPlane.get_vector": lambda m: m((1.0, 1.0)),
    "class:Axes.plot_line_graph": lambda m: m([0.0, 1.0, 2.0], [1.0, 0.0, 1.0]),
    "class:FunctionGraph.get_point_from_function": lambda m: m(0.5),
    "class:ParametricFunction.get_point_from_function": lambda m: m(0.5),
    "class:ArrowVectorField.get_vector": lambda m: m((1., 2.)),
    "class:ArrowVectorField.scale_func": lambda m: m(lambda p: p, 2.),
    "class:BarChart.get_bar_labels": _measured(lambda m: m()),
    "class:SampleSpace.divide_vertically": lambda m: m(.3),
    "class:StreamLines.end_animation": lambda m: (m.__self__.start_animation(), m()),
    "class:BarChart.change_bar_values": lambda m: m([2, 1]),
    "class:NumberPlane.get_vector": lambda m: m((1.0, 1.0)),
    "class:ComplexPlane.n2p": lambda m: m(1 + 1j),
    "class:ComplexPlane.number_to_point": lambda m: m(1 + 1j),
    "class:ComplexPlane.add_coordinates": _measured(lambda m: m()),
    "camera.auto_zoom": lambda m: m([_path()]),
}


def _child_samples() -> dict:
    """A child's own samples, kept in its package (`<package>.tests.coverage_samples`)."""
    import importlib

    out = {}
    for package in ("palladion.animation",):
        try:
            module = importlib.import_module(f"{package}.tests.coverage_samples")
        except ModuleNotFoundError as e:
            if e.name not in (f"{package}.tests", f"{package}.tests.coverage_samples"):
                raise
            continue
        out.update(module.SAMPLES)
    return out


SAMPLES.update(_child_samples())


def _construct(name: str):
    target = getattr(palladion, name)
    if name in SAMPLES:
        return SAMPLES[name](target)
    return target(0.5) if callable(target) and not isinstance(target, type) else target()


def _instance(receiver: str):
    """The object a receiver's names are read on, or _MISSING while it is not built."""
    if receiver == "Mobject":
        return _family()
    if receiver == "Scene":
        return Scene()
    if receiver == "Animation":
        return Wait()
    if receiver == "config":
        return palladion.config
    if receiver == "camera":
        return getattr(Scene(), "camera", _MISSING)
    if receiver == "animate":
        return getattr(_family(), "animate", _MISSING)
    if receiver == "tracker":
        return getattr(palladion, "ValueTracker", _MISSING)
    if receiver.startswith("class:"):
        name = receiver[len("class:"):]
        return _construct(name) if hasattr(palladion, name) and name not in MISSING["top"] else _MISSING
    raise AssertionError(receiver)


_BASES = {"subclass:Mobject": VMobject, "subclass:Scene": Scene, "subclass:Animation": Animation}


def _animated(name: str):
    """A handle whose `.animate` a row of the builder reads `name` on: the first of a path
    family, a tracker, an equation and a line whose class has the method (Manim's builder
    is every mobject's), or _MISSING."""
    for make in (_family, lambda: palladion.ValueTracker(0.0), lambda: palladion.MathTex("x"), palladion.Line):
        h = make()
        if hasattr(type(h), name):
            return h
    return _MISSING


def _missing(row) -> str | None:
    """What of the row's place does not exist yet, or None."""
    if row.receiver == "animate" and row.check == "has":
        return f"animate.{row.name}" if _animated(row.name) is _MISSING else None
    if row.receiver == "top":
        name = row.counterpart if row.check in ("construct", "call", "name", "covered") else row.name
        there = hasattr(palladion, name) and (name not in MISSING["top"] or row.check == "raise")
        return None if there else f"palladion.{name}"
    if row.receiver in _BASES:
        return None
    target = _instance(row.receiver)
    if target is _MISSING:
        return row.receiver
    if row.check in ("has", "kept") and not hasattr(target, row.name):
        return f"{row.receiver}.{row.name}"
    return None


def _op(row):
    """The author's line that writes `row`'s name where it lives: one line each, which
    is the line the diagnostic must name."""
    if row.check == "covered":
        return lambda: getattr(palladion, row.counterpart)()
    if row.receiver == "top" and row.name == "config":
        return lambda: palladion.config.media_dir
    if row.receiver == "top":
        return lambda: getattr(palladion, row.name)()
    if row.receiver == "tracker":
        return lambda: float(palladion.ValueTracker(1.0).get_value())
    if row.receiver == "subclass:Scene":
        return lambda: type("S", (Scene,), {row.name: lambda self: None})().to_wire()
    if row.receiver == "subclass:Animation":
        return lambda: type("A", (Animation,), {row.name: lambda self, *a: None})()
    target = _instance(row.receiver)
    if row.access == "set":
        return lambda: setattr(target, row.name, None)
    if row.access == "call":
        given = (VMobject(),) if (row.receiver, row.name) == ("Mobject", "become") else ()
        return lambda: getattr(target, row.name)(*given)
    return lambda: getattr(target, row.name)


# Methods the SDK has under Manim's name whose work another child builds: (receiver,
# name) -> that child. Each raises NotImplementedError until then (a strict xfail, so a
# built one passes the gate only once it leaves this list).
DEFERRED = {("Mobject", "set_sheen"): "C2",
            # `.animate` refuses these, naming V5's animation (owners.ROW_CHILD)
            ("animate", "apply_function"): "V5", ("animate", "apply_complex_function"): "V5"}


def _param(r):
    marks = ()
    if (r.receiver, r.name) in DEFERRED:
        marks = pytest.mark.xfail(strict=True, raises=NotImplementedError,
                                  reason=f"built by {DEFERRED[(r.receiver, r.name)]}")
    return pytest.param(r, id=f"{r.child}:{r.receiver}:{r.name}", marks=marks)


@pytest.mark.parametrize("row", [_param(r) for r in ROWS])
def test_row(row):
    missing = _missing(row)
    if missing is not None:
        if row.child in PENDING:
            pytest.xfail(f"pending {row.child}: {missing} is not built")
        pytest.fail(f"{row.where}: {missing} is not built, and {row.child} is not pending")
    if row.check == "construct":
        _construct(row.counterpart)
    elif row.check == "call":
        _construct(row.counterpart)
    elif row.check == "name":
        pass  # the place exists (`_missing`)
    elif row.check == "has" and row.access == "call":
        _call(row)
    elif row.check == "has":
        getattr(_instance(row.receiver), row.name)
    elif row.check == "bare":
        _assert_raises(_op(row), row.form[:40])
        palladion.Mobject(VMobject().node)  # Mobject(node) stays the wrapper (design ruling D, M2)
    elif row.receiver == "tracker":  # a tracker's value used as a number: root I1's diagnostic (AD3)
        _assert_raises(_op(row), code="TIME_VARYING_READ")
    elif row.check in ("raise", "hook", "covered"):
        _assert_raises(_op(row), "" if row.check == "covered" else row.form[:60])
    elif row.receiver == "top":  # kept
        _construct(row.name)
    elif row.receiver in _BASES:  # kept: an author's subclass may define it
        base = _BASES[row.receiver]
        sub = type("Sub", (base,), {row.name: lambda self, *a: None})
        if base is not VMobject:
            sub()
    else:  # kept: at its receiver, and not an idiom
        getattr(_instance(row.receiver), row.name)


def _call(row) -> None:
    """A `call` row: the name is a method at its receiver, and a call with samples runs.
    A method of `.animate` takes its arguments as the handle's own method does."""
    if row.receiver == "animate":
        handle = _animated(row.name)
        method, own = getattr(handle.animate, row.name), getattr(handle, row.name)
        key = f"{'Mobject' if isinstance(handle, VMobject) else type(handle).__name__}.{row.name}"
    else:
        method = own = getattr(_instance(row.receiver), row.name)
        key = f"{row.receiver}.{row.name}"
    assert callable(method), f"{row.where}: {row.receiver}.{row.name} is not a method"
    if key in CALLS:
        return CALLS[key](method)
    args = []
    for p in inspect.signature(own).parameters.values():
        if p.default is not p.empty or p.kind in (p.VAR_POSITIONAL, p.VAR_KEYWORD, p.KEYWORD_ONLY):
            continue
        assert p.name in ARGUMENTS, f"{row.where}: no sample for {row.name}'s parameter {p.name!r} (ARGUMENTS)"
        args.append(ARGUMENTS[p.name]())
    result = method(*args)
    if inspect.isgenerator(result):
        list(result)


def _assert_raises(op, form: str = "", code: str = "MANIM_IDIOM") -> None:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == code, str(e)
    assert (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    assert form in str(e), str(e)


def test_run_is_the_packages_own_name():
    """`run` (C1's entry point, which `palladion/__init__.py` exports beside the
    vocabulary) is no row of the table: Manim has no such name."""
    assert all(r.name != "run" for r in ROWS)


def test_a_call_row_fails_when_its_method_is_not_a_method(monkeypatch):
    row = next(r for r in ROWS if r.receiver == "Mobject" and r.name == "get_center")
    assert row.check == "has" and row.access == "call"
    test_row(row)
    monkeypatch.setattr(VMobject, "get_center", 0)
    with pytest.raises(AssertionError, match="is not a method"):
        test_row(row)


def test_a_name_on_several_classes_has_a_row_at_each():
    rows = {(r.receiver, r.child) for r in ROWS if r.name == "get_mobject_parts"}
    assert {("class:TransformMatchingShapes", "V5"), ("class:TransformMatchingTex", "V6")} <= rows


def test_the_deferred_methods_are_rows():
    keys = {(r.receiver, r.name) for r in ROWS if r.check == "has" and r.access == "call"}
    assert set(DEFERRED) <= keys


def test_a_built_row_raising_not_implemented_fails(monkeypatch):
    row = next(r for r in ROWS if r.receiver == "Mobject" and r.name == "get_center")

    def pending(self):
        raise NotImplementedError("get_center is not in the package yet (V4)")

    monkeypatch.setattr(VMobject, "get_center", pending)
    with pytest.raises(NotImplementedError):
        test_row(row)
