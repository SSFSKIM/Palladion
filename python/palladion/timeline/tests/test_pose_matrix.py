"""The small pld-ir gate. The full differential runner is pose_matrix.py.

pose_expected.json lists exceptions for this fixed slice only. 'regression'
means a new refusal of a read answered correctly at 7956331ef. 'refused'
is a named refusal, not a known wrong answer. Pin these by observation, not
by script: a second bug in an already failing script must still fail the gate.
"""

import json
from pathlib import Path

import pytest

from palladion.animation.tests.test_transform_typeset_build import daemon  # noqa: F401

from .pose_cases import BOUNDARIES, SMOKE
from .pose_matrix import reproducer, run

EXPECTED = json.loads(Path(__file__).with_name("pose_expected.json").read_text())


@pytest.mark.parametrize("case", SMOKE, ids=lambda c: c.name)
def test_played_pose(case, pld_ir):
    assert EXPECTED.keys() <= {c.name for c in SMOKE}, "remove exceptions for retired programs"
    row = run([case], pld_ir.exe, pld_ir.tmp)["scripts"][case.name]
    # Strict expected failures. A fix (including replacing a silent mismatch
    # with a diagnostic) requires revisiting its entry. No build failure or
    # incidental Python exception is an expected refusal.
    expected = {key: "mismatch" if kind == "mismatch" else "PLAY_READ_UNKNOWN"
                for kind, keys in EXPECTED.get(case.name, {}).items() for key in keys}
    actual = {key: cell["code"] if cell["status"] == "refused" else cell["status"]
              for key, cell in row["cells"].items() if cell["status"] != "match"}
    changes = {key for key in actual.keys() | expected.keys() if actual.get(key) != expected.get(key)}
    if changes:
        details = {key: row["cells"].get(key) for key in sorted(changes)}
        pytest.fail(f"{case.name}: unexpected outcomes or stale exceptions: {details}\n"
                    + reproducer(row, sorted(changes)))


@pytest.mark.parametrize("case", BOUNDARIES, ids=lambda c: c.name)
def test_pose_boundary(case, pld_ir, request):
    if case.carrier in ("flex", "grid"):
        request.getfixturevalue("daemon")
    row = run([case], pld_ir.exe, pld_ir.tmp)["scripts"][case.name]
    for key, cell in row["cells"].items():
        if case.verb == "join" and cell.get("code") == "PLAY_READ_UNKNOWN":
            continue  # the layout pose is solved only at build
        assert cell["status"] == "match", (key, cell, row["script"])
