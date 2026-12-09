"""`pld-ir` for the mobject tests that build packages: the timeline tests' `pld_ir`
fixture (PALLADION_PLD_IR, else this checkout's release build; without one they skip,
unless PALLADION_REQUIRE_PLD_IR=1)."""

from __future__ import annotations

import importlib.util
from pathlib import Path

_TIMELINE = Path(__file__).resolve().parents[2] / "timeline" / "tests" / "conftest.py"
_spec = importlib.util.spec_from_file_location("_palladion_timeline_conftest", _TIMELINE)
_timeline = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_timeline)

pld_ir = _timeline.pld_ir
