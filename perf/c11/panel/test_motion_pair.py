"""The two cuts must be compared at the same boundary, not just by the histogram."""
import numpy as np
import pytest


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
