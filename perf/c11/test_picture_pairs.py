"""Runs of avoidable work do not span held keys, missing frames or real motion."""
import pytest

from perf.c11 import picture_pairs as pairs


def test_account_for_both_sides_of_a_refusal_and_only_charge_key_changes():
    keys = list("abbcdefgh")
    rows = list(enumerate(zip(keys, ["start", "equal", "equal", "equal", "equal", "color",
                                     "start", "different", "equal"])))
    result = pairs.summary(keys, [[i, *row] for i, row in rows])
    assert result["changed_keys"] == 7
    assert result["unobserved_changes"] == 2
    assert result["equal_runs"] == [[1, 1], [3, 4], [8, 8]]
    assert result["equal_changes"] == 4
    assert result["refused_frames"] == {"color": 1}


def test_refuse_same_key_different_picture_and_incomplete_or_wrong_timeline():
    for bad in ([[0, "a", "start"]], [[0, "a", "start"], [1, "b", "different"]],
                [[0, "a", "start"], [1, "a", "different"]], [[0, "a", "color"], [1, "a", "equal"]]):
        with pytest.raises(ValueError):
            pairs.summary(["a", "a"], bad)
