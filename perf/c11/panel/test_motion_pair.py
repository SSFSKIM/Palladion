"""The two cuts must be compared at the same boundary, not just by the histogram."""
import json
from pathlib import Path

import numpy as np
import pytest


def test_rebuilt_controls_recover_the_full_reference_histograms():
    root = Path(__file__).parent
    prior = {r["name"]: r for r in map(json.loads, (root/"holds.jsonl").read_bytes().splitlines())
             if r["split"] == "development"}
    controls = json.loads((root/"chain/controls.json").read_bytes())
    assert len(controls) == len(prior)-1
    assert set(prior) - {r["name"] for r in controls} == {"flask"}  # refused build
    for r in controls:
        original = prior[r["name"]]
        assert original["movie_sha256"] == r["movie_sha256"]
        zero, small, medium, broad = (x+y for x, y in zip(original["held"], original["changed"], strict=True))
        matrix = r["reference_to_port"]
        assert list(map(sum, matrix)) == [zero, small+medium, broad]
        assert len(r["only_reference_broad"]) == matrix[2][0]+matrix[2][1]
        assert len(r["only_port_broad"]) == matrix[0][2]+matrix[1][2]


def test_compared_both_sampled_originals_at_the_forecast_package_and_key_schedule():
    from perf.c11.panel import transfer
    _, shots = transfer.frozen()
    for name, shot in shots.items():
        directory = transfer.ROOT.parents[1]/"library"/name
        record = json.loads((directory/"motion.json").read_bytes())
        ref = json.loads((directory/"source.json").read_bytes())
        assert record["movie_sha256"] == ref["movie_sha256"]
        assert record["input_sha256"] == shot["input_sha256"]
        assert sum(map(sum, record["reference_to_port"])) == shot["frames"]-1
        for field in ("package_hash", "key_digest"):
            assert record[field] == shot["cpu"]["first"][field]


def test_displaced_ink_is_not_a_match_even_when_transition_classes_agree():
    from perf.c11.panel.motion_pair import transition_pairs
    a = np.array([[16, 59, 60, 128]], dtype=np.uint8)
    b = np.array([[60, 128, 16, 59]], dtype=np.uint8)
    result = transition_pairs([a, b, b], [b, a, b], 3)
    assert result["ink"] == dict(intersection=2, union=10, worst_position=0, worst_iou=0)
    blank = a * 0
    assert transition_pairs([blank], [blank], 1)["ink"]["worst_position"] is None


def test_same_total_broad_motion_can_land_on_completely_different_positions():
    from perf.c11.panel.motion_pair import transition_pairs
    quiet = np.zeros((20, 20), dtype=np.uint8)
    broad = quiet + 16
    local = broad.copy()
    local[2, 1] = 0
    first = [quiet, broad, broad, local]
    other = [quiet, quiet, broad, local]
    result = transition_pairs(first, other, 4)
    assert result["reference_to_port"] == [[0, 0, 1], [0, 1, 0], [1, 0, 0]]
    assert result["only_reference_broad"] == [1] and result["only_port_broad"] == [2]
    for a, b in ((first, other[:-1]), (first[:-1], other[:-1])):
        with pytest.raises(ValueError):
            transition_pairs(a, b, 4)
