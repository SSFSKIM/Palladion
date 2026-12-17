"""Separate edits that move keys from edits that touch many pixels."""
import pytest

from perf.c11 import footprint


def test_nonholds_and_all_changed_positions_have_different_denominators():
    # Pixel-identical edits still count. Revisited keys are not adjacent holds.
    a, b = "aaaab", "axxyx"
    rows = [[0, "a", "a", None, None], [1, "a", "x", 1, 1],
            [2, "a", "x", 1, 1], [3, "a", "y", 0, 0], [4, "b", "x", 300, 3]]
    r = footprint.reduce(a, b, rows)
    assert r["changed"] == dict(positions=4, equal=1, pixels=302, cells=5)
    assert r["nonholds"] == dict(positions=3, equal=1, pixels=301, cells=4)
    assert r["counts"] == [[1, 1, 1], [2, 1, 1], [3, 0, 0], [4, 300, 3]]
    for broken in ([0, "a", "a", 0, 0], [0, "x", "a", None, None],
                   [1, "a", "x", 1, 2], [1, "a", "x", 257, 1], [1, "a", "y", 1, 1]):
        invalid = rows.copy()
        invalid[broken[0]] = broken
        with pytest.raises(ValueError):
            footprint.reduce(a, b, invalid)
    with pytest.raises(ValueError):
        footprint.reduce(a, b, rows[:-1])

def test_recorded_consumer_work_excludes_secondary_zoom_and_changed_holds():
    report = footprint.recorded()
    assert len(report["shots"]) == 16 and "zoom" not in report["shots"]
    assert report["zoom"]["nonholds"] == 258
    assert report["zoom"]["excluded_description_changes"] == 4
    total = report["totals"]
    assert total["nonholds"]*8100 == 67_424_400
    assert total["writes"] == 5_377_891
    assert total["holds"] == 3002
    assert total["cells"] == sum(row["cells"] for row in report["shots"].values())
    assert report["shots"]["camera_pixels"]["writes"] == 45*8100
