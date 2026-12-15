"""Sensitivity to bursts, not a count of nominally independent benchmark repeats."""
import pytest

from perf.c11.pressure import compare


def test_count_bursts_within_the_shot():
    # Same total saving, two distinct distributions. 14 of the 15 in a window
    # crossing a multiple of ten. The other saving is outside that window.
    a = [0] * 30
    b = [0] * 30
    a[7:14] = [2] * 7
    a[-1] = 1
    out = compare(217, a, b)
    assert out["saved"] == 15
    assert out["largest_ten_frame_saving"] == 14
    assert out["remaining_saving"] == 1
    assert out["worst_ten_frame_loss"] == 0
    assert compare(217, b, a)["worst_ten_frame_loss"] == 14


def test_does_not_turn_a_regression_into_a_gain():
    x = compare(0, [1] * 10 + [0] * 10, [0] * 10 + [2] * 10)
    assert x["saved"] == -10
    assert x["remaining_saving"] == -20
    with pytest.raises(ValueError):
        compare(0, [1] * 10, [0] * 11)
