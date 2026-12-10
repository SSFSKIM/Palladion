"""M4's warps as members of a lagged group against Manim (`golden.py`; V5, M4): each
member's map on the group's clock (`Compiler.clock`), its progress clamped, its points
captured as the group begins, a start between two frames included; `PhaseFlow` steps at
the group's frames, in a group played longer than its members too."""

from __future__ import annotations

import pytest

from . import golden
from ._warp_functions import namespace

CASES = golden.load("v5_warp_groups")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())
