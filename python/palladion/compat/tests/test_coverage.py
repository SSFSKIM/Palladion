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

import pytest

import palladion
from palladion.compat.table import ROWS
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VMobject
from palladion.timeline import Animation, Scene, Wait

# The children whose rows are not all built: a row of theirs whose place is missing is pending.
PENDING = {"C2+C5", "V3-M3", "V3-helpers", "V4", "V5", "V6", "V7", "V8", "V9"}

# How a counterpart constructs (or a function is called), where it needs arguments.
SAMPLES = {
    "FadeIn": lambda cls: cls(VMobject()),
    "MathTex": lambda cls: cls("x"),
    "CurvesAsSubmobjects": lambda cls: cls(VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])),
    "squish_rate_func": lambda f: f(palladion.smooth)(0.5),
    "not_quite_there": lambda f: f(palladion.smooth)(0.5),
}

_MISSING = object()


def _construct(name: str):
    target = getattr(palladion, name)
    if name in SAMPLES:
        return SAMPLES[name](target)
    return target(0.5) if callable(target) and not isinstance(target, type) else target()


def _instance(receiver: str):
    """The object a receiver's names are read on, or _MISSING while it is not built."""
    if receiver == "Mobject":
        return VMobject()
    if receiver == "Scene":
        return Scene()
    if receiver == "Animation":
        return Wait()
    if receiver == "config":
        return palladion.config
    if receiver == "camera":
        return getattr(Scene(), "camera", _MISSING)
    if receiver == "animate":
        return getattr(VMobject(), "animate", _MISSING)
    if receiver == "tracker":
        return getattr(palladion, "ValueTracker", _MISSING)
    if receiver.startswith("class:"):
        name = receiver[len("class:"):]
        return _construct(name) if hasattr(palladion, name) else _MISSING
    raise AssertionError(receiver)


_BASES = {"subclass:Mobject": VMobject, "subclass:Scene": Scene, "subclass:Animation": Animation}


def _missing(row) -> str | None:
    """What of the row's place does not exist yet, or None."""
    if row.receiver == "top":
        name = row.counterpart if row.check in ("construct", "call", "name", "covered") else row.name
        return None if hasattr(palladion, name) else f"palladion.{name}"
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
        return lambda: getattr(target, row.name)()
    return lambda: getattr(target, row.name)


@pytest.mark.parametrize("row", ROWS, ids=[f"{r.child}:{r.receiver}:{r.name}" for r in ROWS])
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
    elif row.check in ("name", "has"):
        pass  # the place exists (`_missing`)
    elif row.check == "bare":
        _assert_raises(_op(row), row.form[:40])
        palladion.Mobject(VMobject().node)  # Mobject(node) stays the wrapper (design ruling D, M2)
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
