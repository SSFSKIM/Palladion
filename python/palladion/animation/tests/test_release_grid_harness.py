"""The release-parity grid's harness (`release_grid.run`) classifies a case by how its compile ends: here,
without the grid's copy, one floor case built by hand. A case head 1's admission refuses is a bake scene under the
Python stepped bake, whose plain compile ends in BAKE_NEEDS_RUNNER with the admission's refusal as its cause: the
harness counts it as the admission's, by clause, as head 1 did."""

from __future__ import annotations

from types import SimpleNamespace

from . import release_grid as G

# "H bare d=1 | step" of release_parity_floor_step: x's step takes dt under an Indicate of x (a suspender of its
# family), refused by clause 5 of the admission
_FLOOR = {"name": "H bare d=1 | step", "objects": ["x", "y"], "add": ["x", "y"], "write": "step", "fps": 10}
_RP = SimpleNamespace(form=lambda case: "Sequential(Indicate(x, run_time=1))")


def test_a_floor_case_the_admission_refuses_counts_as_its_clause():
    assert G.run(_RP, _FLOOR, pld_ir=None) == ("admission", "clause 5")


def test_a_needs_runner_with_no_admission_cause_stays_an_error(monkeypatch):
    from palladion.ir.diagnostics import DiagnosticError

    monkeypatch.setattr(G, "build_scene", lambda rp, case: (_ for _ in ()).throw(DiagnosticError(
        "BAKE_NEEDS_RUNNER", "a scene with a Do and no samples", None, None)))
    kind, text = G.run(_RP, _FLOOR, pld_ir=None)
    assert kind == "error" and "BAKE_NEEDS_RUNNER" in text
