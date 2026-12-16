"""Runs of avoidable work do not span held keys, missing frames or real motion."""
import json
from pathlib import Path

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
    assert result["transitions"] == "sEeEECSDE"


def test_replay_linux_census_without_rendering():
    # Adjacency needs only a change bit, not the full identity of each key.
    path = Path(__file__).with_name("picture-pairs-linux.jsonl")
    names = []
    status = {s[0]: s for s in ("start", "color", "tier1", "equal", "different")}
    for row in map(json.loads, path.read_text().splitlines()):
        names.append(row["name"])
        stream = row["transitions"]
        assert len(stream) == row["frames"]
        keys, rows = [], []
        key = 0
        for i, code in enumerate(stream):
            key += code.isupper()
            keys.append(key)
            rows.append([i, key, status[code.lower()]])
        observed = pairs.summary(keys, rows)
        assert observed == {k: row[k] for k in observed}
    assert len(set(names)) == len(names) == 23


def test_refuse_same_key_different_picture_and_incomplete_or_wrong_timeline():
    for bad in ([[0, "a", "start"]], [[0, "a", "start"], [1, "b", "different"]],
                [[0, "a", "start"], [1, "a", "different"]], [[0, "a", "color"], [1, "a", "equal"]]):
        with pytest.raises(ValueError):
            pairs.summary(["a", "a"], bad)
