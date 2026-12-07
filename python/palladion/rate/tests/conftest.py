"""`pld-ir` for the rate functions' engine check: PALLADION_PLD_IR, else this checkout's
release build. Without one the check skips, unless PALLADION_REQUIRE_PLD_IR=1 (C3's job)."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture(scope="session")
def pld_ir_exe() -> str:
    p = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(p):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return p
