"""M4's warps as members of a lagged group against Manim (`golden.py`; V5, M4): each
member's map on the group's clock, its progress clamped, its points captured as the group
begins, a start between two frames included.

The group's clock is the kernel's (`Compiler.warp`, V3's `timeline/compile.py`): until it
writes a member's warp on the group's interval, a member's warp runs over its own
frame-rounded interval and these cases fail (strict xfail, naming the patch)."""

from __future__ import annotations

import pytest

from palladion.timeline import compile as kernel

from . import golden
from ._warp_functions import namespace

CASES = golden.load("v5_warp_groups")
CLOCK = pytest.mark.xfail(not hasattr(kernel, "_on_group_clock"), raises=AssertionError, strict=True,
                          reason="the kernel writes a lagged member's warp on its own interval: V3's patch "
                                 "v3-warp-group-clock.patch (Compiler.warp, lagged_with_branches)")


@CLOCK
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())
