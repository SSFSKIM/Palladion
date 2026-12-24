"""Labels that stand for an axis's numbers, by value, by a function or by the scale, look as its numbers are to look."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


@pytest.mark.parametrize("numbers", [({1: "one", 2: "two"}, True), (lambda v: f"{v:g}%", P.multiples_of(1, "u"))])
def test_labels_take_the_look_the_numbers_are_given(numbers) -> None:
    look = {"color": "#ff0000", "z_index": 3, "include_background_rectangle": True}
    ax = P.Axes((0, 2), (0, 4), axis_config={"decimal_number_config": look}, numbers=numbers)
    log = P.NumberLine((0, 3), length=6, scaling=P.LogBase(10), include_numbers=True, decimal_number_config=look)
    made = [m for part in ("numbers", "labels") for axis in (*ax.axes, log) for m in getattr(axis, part, ())]
    assert len(made) > 6
    for m in made:
        assert m.z_index == 3 == m.background_rectangle.z_index
        assert m.get_color().hex.lower() == "#ff0000"
