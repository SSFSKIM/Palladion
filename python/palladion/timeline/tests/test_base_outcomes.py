"""The default path against the base (C3 AD17 stage A, term A): every recorded case and hand
row compiles at the head to the outcome it had at the base commit `base_outcomes.json`
names (the same wire up to its schema version, or a refusal of the same code and message).
The wires' digests (`base_outcomes.versionless`, blind to the schema version) were taken on linux; a platform without its own compares whether each case builds, and each
refusal exactly (its message names no platform's path).
`base_outcomes.py` says how the file is made; it is regenerated, in a commit of its own, whenever the base moves, and every case
whose outcome moves then is listed.

`outcomes` are the solved route's (the solve page: the build's solve orders a `Parallel`; C3's job has the solver).
`windows` holds the base's outcome of each case whose solved outcome moved, which the windows route (no solver
found: the model answers from the tree, as at the base) keeps; with no solver they are compared instead."""

from __future__ import annotations

import json
import sys
from pathlib import Path

from . import base_outcomes as B

ROOT = Path(__file__).resolve().parents[4]
FILE = Path(__file__).with_name("base_outcomes.json")


def _compare(monkeypatch, windows: bool) -> None:
    monkeypatch.chdir(ROOT)  # a wire's sites name files from the working directory, as at the base's run
    want = json.loads(FILE.read_text())
    if windows:  # the windows route: the base's outcomes, every one
        want["outcomes"] = {**want["outcomes"], **want.get("windows", {})}
    got = B.outcomes(B.sources())
    assert set(got) == set(want["outcomes"]), "the cases changed: regenerate base_outcomes.json"
    if not sys.platform.startswith("linux"):  # the wire's bytes are the platform's: built, or the refusal

        def coarse(o: str) -> str:
            return "built" if o.startswith("sha256:") else o

        want = {"base": want["base"], "outcomes": {n: coarse(o) for n, o in want["outcomes"].items()}}
        got = {n: coarse(o) for n, o in got.items()}
    moved = {n: (want["outcomes"][n], o) for n, o in got.items() if o != want["outcomes"][n]}
    assert moved == {}, f"{len(moved)} cases moved from the base ({want['base']}): {moved}"


def test_every_case_compiles_on_the_default_path_as_at_the_base(monkeypatch, needs_solver) -> None:
    """The solved route (C3's job): the base's outcomes but for `moved`'s solved-route moves."""
    _compare(monkeypatch, windows=False)


def test_with_the_solver_hidden_every_case_compiles_as_at_the_base(monkeypatch, windows_route) -> None:
    """The windows route (no solver: a bare checkout) is the base's, every case, byte for
    byte where the digests are this platform's: the solve page's rule that a compile with
    no solver answers as before the solve was asked."""
    _compare(monkeypatch, windows=True)


def test_in_every_case_the_timing_wire_carries_the_table_to_wire_writes(monkeypatch, needs_solver) -> None:
    """Main's condition on `Scene.timing_wire` (one account, not two): at the end of every
    case's compile, where the compile writes the scene's wire, the timing wire of the same
    core carries the same timing table, root, cues and frame rate, field by field
    (`timing_record`). Every case that reaches its wire is compared; a case refused before
    it has no wire to compare against."""
    from palladion.core.tests.test_timing_reads import timing_record
    from palladion.timeline import compile as C

    compared, differ = [], []
    real = C.Compiler.check_solve

    def check(self, wire):
        whole, alone = timing_record(wire), timing_record(self.core.timing_wire())
        compared.append(None)
        if whole != alone:
            differ.append((len(compared), whole, alone))
        return real(self, wire)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    monkeypatch.chdir(ROOT)
    got = B.outcomes(B.sources())
    built = sum(o.startswith("sha256:") for o in got.values())
    assert len(compared) >= built > 0 and differ == [], differ[:1]


def test_a_refusal_is_recorded_by_its_code_and_its_message() -> None:
    """Two refusals of one class with different messages are different outcomes."""
    a = B.outcome("one", {"source": "raise NotImplementedError('the first reason')\n", "leaves": []})
    b = B.outcome("two", {"source": "raise NotImplementedError('another reason')\n", "leaves": []})
    assert a.startswith("refused:NotImplementedError:") and b.startswith("refused:NotImplementedError:") and a != b


def test_an_import_error_fails_the_run_and_is_never_an_outcome() -> None:
    """An SDK that does not import (the base's not on the path) is no refusal of every row."""
    import pytest

    with pytest.raises(ImportError):
        B.outcome("x", {"source": "import palladion_no_such_module\n", "leaves": []})

