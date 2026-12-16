"""A constant port key cannot describe two different rendered pictures."""
import numpy as np
import pytest


def test_distinguish_a_local_reference_change_during_a_hold_from_key_churn():
    from perf.c11.panel.holds import compare
    # 0.01% of 20,000 = two pixels. Falling edges count too.
    planes = np.zeros((6, 100, 200), dtype=np.uint8)
    planes[1:, 0, 0] = 16
    planes[2, 1, :2] = 255
    planes[4:, 2, :] = 32
    result = compare(iter(planes), ["a", "a", "a", "a", "b", "a"])
    assert result["held"] == [0, 1, 2, 0]
    assert result["changed"] == [1, 0, 0, 1]
    assert result["largest_held_change"] == dict(position=2, pixels=2)
    assert result["longest_held_motion"] == [2, 3]


def test_pairing_is_exact_and_does_not_compare_across_cuts():
    from perf.c11.panel.holds import compare
    planes = np.zeros((3, 3, 3), dtype=np.uint8)
    for keys in (["a"]*2, ["a"]*4):
        with pytest.raises(ValueError):
            compare(iter(planes), keys)
    quiet = compare(iter(planes), ["a"]*3)
    assert quiet["largest_held_change"] is None and quiet["longest_held_motion"] is None


def test_churn_when_reference_is_quiet_is_not_always_an_identical_frame():
    from perf.c11.panel.holds import compare
    y = np.zeros((8, 3, 3), dtype=np.uint8)
    y[2:, 0, 0] = 15
    y[5, 1, 0] = 16
    result = compare(iter(y), list("abccdefg"))
    assert result["longest_quiet_change"] == [1, 2]
    assert result["identical_y_changed_key"] == 3
