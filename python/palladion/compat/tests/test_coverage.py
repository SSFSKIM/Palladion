"""C3's coverage, row by row (parent-level acceptance item 1), generated from the table.

For every row of `palladion.compat.table` (C3's entries of the coverage classification,
`compat/regen.py`): a `same` or `better` entry is importable from `palladion` under its
counterpart name and constructs; a `general` name raises `MANIM_IDIOM` where it is
written, at the author's line and naming its form; a `general` name the SDK keeps for
its counterpart is there and does not raise. So the classification and the SDK cannot
drift: a row the SDK does not answer fails, and the table cannot fall behind the
classification (`test_idiom_table.py`).

A row whose child has not landed is expected to fail and is reported as `xfailed` with
its child in the reason; it is strict, so a row that starts passing fails until it
leaves `PENDING`. A child that lands takes its key out of `PENDING` (or the names it
built, out of its set). `run` is the package's own entry point, outside the vocabulary.
"""

from __future__ import annotations

import pytest

import palladion
from palladion.compat.table import ROWS
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VMobject
from palladion.timeline import Animation, Scene, Wait

ALL = None
# The rows not in the SDK yet, by child: ALL of a child's rows, or a set of names.
PENDING = {
    "V3": {"VDict", "CurvesAsSubmobjects", "DashedVMobject", "Point", "OpenGLCurvesAsSubmobjects"},
    "V3-M3": ALL,
    "V4": ALL,
    "V5": ALL,
    "V6": ALL,
    "V7": ALL,
    "V9": ALL,
}
# Rows of a pending child that the SDK already answers (the fixture vocabulary of AD12).
READY = {"FadeIn", "Wait", "Axes", "MathTex"}

# How a counterpart constructs, where its constructor needs arguments.
SAMPLES = {
    "FadeIn": lambda cls: cls(VMobject()),
    "MathTex": lambda cls: cls("x"),
    "squish_rate_func": lambda f: f(palladion.smooth)(0.5),
    "not_quite_there": lambda f: f(palladion.smooth)(0.5),
}


def _pending(row) -> bool:
    names = PENDING.get(row.child, ())
    return row.name not in READY and (names is ALL or row.name in names)


def _params():
    out = []
    for r in ROWS:
        marks = [pytest.mark.xfail(strict=True, reason=f"pending {r.child}")] if _pending(r) else []
        out.append(pytest.param(r, id=f"{r.child}:{r.receiver}:{r.name}", marks=marks))
    return out


def _construct(name: str):
    target = getattr(palladion, name)
    return SAMPLES.get(name, lambda c: c(0.5) if callable(c) and not isinstance(c, type) else c())(target)


def _instance(receiver: str):
    if receiver == "Mobject":
        return VMobject()
    if receiver == "Scene":
        return Scene()
    if receiver == "Animation":
        return Wait()
    if receiver == "camera":
        return Scene().camera
    if receiver == "animate":
        return VMobject().animate
    if receiver == "config":
        return palladion.config
    if receiver.startswith("class:"):
        return _construct(receiver[len("class:"):])
    raise AssertionError(receiver)


_BASES = {"subclass:Mobject": VMobject, "subclass:Scene": Scene, "subclass:Animation": Animation}


def _op(row):
    """The author's line that writes `row`'s name where it lives: one line each, which
    is the line the diagnostic must name."""
    if row.receiver == "top" and row.name == "config":
        return lambda: palladion.config.media_dir
    if row.receiver == "top":
        return lambda: getattr(palladion, row.name)()
    if row.receiver == "tracker":
        return lambda: float(palladion.ValueTracker(1.0).get_value())
    if row.receiver in _BASES:
        return lambda: type("Sub", (_BASES[row.receiver],), {row.name: lambda self: None})
    target = _instance(row.receiver)
    if row.access == "set":
        return lambda: setattr(target, row.name, None)
    return lambda: getattr(target, row.name)


@pytest.mark.parametrize("row", _params())
def test_row(row):
    if row.check == "construct":
        _construct(row.counterpart)
    elif row.check == "bare":
        _assert_raises(_op(row))
        palladion.Mobject(VMobject().node)  # Mobject(node) stays the wrapper (design ruling D, M2)
    elif row.check == "raise":
        _assert_raises(_op(row), row.form[:60])
    elif row.receiver == "top":  # kept
        _construct(row.name)
    elif row.receiver.startswith("subclass:"):  # kept: the SDK's base defines the hook
        assert row.name in dir(_BASES[row.receiver]), f"{row.receiver} has no {row.name}"
    else:  # kept: at its receiver, and not an idiom
        getattr(_instance(row.receiver), row.name)


def _assert_raises(op, form: str = "") -> None:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == "MANIM_IDIOM", str(e)
    assert (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    assert form in str(e), str(e)


def test_run_is_the_packages_own_name():
    """`run` (C1's entry point, which `palladion/__init__.py` exports beside the
    vocabulary) is no row of the table: Manim has no such name."""
    assert all(r.name != "run" for r in ROWS)
