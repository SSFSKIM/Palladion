"""`pld-ir` for the parity tests that build a package: PALLADION_PLD_IR, else this
checkout's release build. Without one those tests skip, unless PALLADION_REQUIRE_PLD_IR=1
(C3's gate job). And the composed set's debts, in the run's summary."""
from __future__ import annotations

import os
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


@pytest.fixture(scope="session")
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return exe


def pytest_terminal_summary(terminalreporter) -> None:
    """The composed set's debts, in every run that loads this directory: a scene owed its
    script fails only on V10's own line (`test_composed.py`), so elsewhere this summary,
    and `parity-owed.txt` among a gate node's artifacts, is where a landing's debts are read."""
    terminalreporter.write_sep("-", "composed parity: scripts owed")
    try:
        sys.path[:0] = [str(HERE), str(HERE / "scenes")]
        import parity_owed

        lines = parity_owed.report()
    except Exception as e:  # off V10's line the debt is reported, never failed (its test fails on the line)
        lines = [f"parity owed: not checked ({type(e).__name__}: {e})"]
    for line in lines:
        terminalreporter.write_line(line)
    artifacts = os.environ.get("PALLADION_ARTIFACTS")
    if artifacts:
        try:
            Path(artifacts).mkdir(parents=True, exist_ok=True)
            Path(artifacts, "parity-owed.txt").write_text("\n".join(lines) + "\n")
        except OSError as e:
            terminalreporter.write_line(f"parity owed: not written to {artifacts} ({e})")
    grid = sys.modules.get("authoring_grid")
    if grid is not None and grid.MOVED:
        terminalreporter.write_sep("-", "authoring grid: gaps that met something else (reported, not failed)")
        for line in grid.MOVED:
            terminalreporter.write_line(line)
