"""Manim's fading animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden

CASES = golden.load("v5_fading")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def test_a_lagged_fade_refuses_a_carrier_that_paints() -> None:
    """A node that paints and carries other members cannot be faded apart from them by
    its opacity. No vocabulary mobject is one today (a path's members are not its node's
    children), so the members are stand-ins; the control is the owner's lagged fade in
    `v5_owned` (an owner that paints nothing is left out of the lag)."""
    from types import SimpleNamespace

    from ..fading import _painted

    class Painting:
        fill_opacity = stroke_opacity = 1.0

        def __init__(self, parent=None):
            self.parent = parent

    top = Painting()
    carrier, member = SimpleNamespace(node=top), SimpleNamespace(node=Painting(top))
    with pytest.raises(NotImplementedError, match="paints and also carries other members"):
        _painted([carrier, member], "FadeIn")
    owner = SimpleNamespace(node=SimpleNamespace(parent=None))
    painted = SimpleNamespace(node=Painting(owner.node))
    assert _painted([owner, painted], "FadeIn") == [painted]
