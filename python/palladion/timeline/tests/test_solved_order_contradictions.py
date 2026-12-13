"""C3's condition on the solved order's stop by name (`scenelist.Contradicted`: the solve
places a play's events out of the play's own order, so presence stops and the owners' table
takes the tree's order): it is met by no recorded scene. Every
recorded case and hand row (`base_outcomes.sources`) and every native-shaped scene the census
makes of the cases (`listcensus.natives`) is compiled on the solved route, and none meets it.
A scene refused for any other reason is not counted."""

from __future__ import annotations

import pytest

from palladion.timeline import scenelist as SL

from . import base_outcomes as B
from .listcensus import natives as N


def _fires(monkeypatch) -> list:
    fired: list = []
    real = SL._solved_windows

    def solved_windows(node, t, solved):
        got = real(node, t, solved)
        if isinstance(got, SL.Contradicted):
            fired.append(got.text)
        return got

    monkeypatch.setattr(SL, "_solved_windows", solved_windows)
    return fired


def _compile(make, name, fired, at) -> None:
    before = len(fired)
    try:
        make().to_wire()
    except ImportError:
        raise
    except Exception:  # noqa: BLE001 - a refusal is no stop of this kind
        pass
    at.extend(f"{name}: {m}" for m in fired[before:])


def test_no_recorded_case_meets_the_solved_order_stop(monkeypatch, needs_solver) -> None:
    fired, at = _fires(monkeypatch), []
    tail = "\nfor _n in _leaves:\n    globals()[_n].node.key = _n\n"
    for name, row in B.sources().items():
        def make(row=row, name=name):
            ns: dict = {"_leaves": row["leaves"]}
            exec(compile(row["source"] + tail, f"<{name}>", "exec"), ns)  # noqa: S102
            return ns["s"]

        _compile(make, name, fired, at)
    assert at == []


@pytest.mark.parametrize("kind", N.KINDS)
def test_no_native_scene_meets_the_solved_order_stop(monkeypatch, needs_solver, kind) -> None:
    fired, at = _fires(monkeypatch), []
    for name in N.CASES:
        _compile(lambda name=name: N.native_scene(name, kind), name, fired, at)
    assert at == []
