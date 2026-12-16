"""A static thumbnail pair does not prove the intervening native pictures held."""
import json

import numpy as np
import pytest

from perf.c11.panel import cadence


def test_spatial_and_temporal_losses_do_not_get_pooled():
    y = np.zeros((14, 20, 20), dtype=np.uint8)
    y[6:, 0, 0] = 16  # Local change surviving at frame 6 but not in a thumbnail.
    y[9, 3, :4] = 255  # Broad transient gone by frame 12.
    y[13, :, :] = 2  # Last partial interval: count native pairs only.
    thumb = np.zeros((3, 2, 2), dtype=np.uint8)
    out = cadence.audit(iter(y), thumb, 14)
    assert out["thumbnail_to_native"] == [[1, 1, 0], [0]*3, [0]*3]
    assert out["native_to_span"] == [[0, 0, 1], [0, 1, 0], [0]*3]
    assert out["native_pairs"] == [10, 1, 2]
    assert out["equal_y_pairs"] == 9
    assert out["trailing_pairs"] == 1
    assert out["thumbnail_quiet_span"] == [0, 1, 1]
    assert json.loads(json.dumps(out))["quiet_changes"] == [[6, 1, 1], [12, 0, 4]]


def test_signed_range_is_not_the_largest_single_adjacent_difference():
    y = np.full((7, 20, 20), 240, dtype=np.uint8)
    y[:, 5, 6] -= np.array([0, 7, 14, 21, 14, 7, 0], dtype=np.uint8)
    thumb = np.zeros((2, 2, 2), dtype=np.uint8)
    out = cadence.audit(y, thumb, 7)
    assert out["native_pairs"] == [6, 0, 0]
    assert out["thumbnail_quiet_span"] == [0, 1, 0]
    for frames, sampled in [(y[:-1], thumb), (y, thumb[:1]), (y, np.repeat(thumb, 2, axis=0))]:
        with pytest.raises(ValueError):
            cadence.audit(frames, sampled, 7)


def test_development_record_conserves_native_and_sampled_intervals():
    from pathlib import Path

    folder = Path(__file__).parent
    panel = json.loads((folder / "manifest.json").read_text())["development"]["shots"]
    rows = [json.loads(s) for s in (folder / "cadence.jsonl").read_text().splitlines()]
    for shot, row in zip(panel, rows, strict=True):
        assert (shot["project"], shot["scene"]) == (row["project"], row["scene"])
        assert sum(row["native_pairs"]) == shot["frames"] - 1
        assert row["equal_y_pairs"] <= row["native_pairs"][0]
        spatial, temporal = row["thumbnail_to_native"], row["native_to_span"]
        assert list(map(sum, spatial)) == [shot["intervals"][k] for k in ("quiet", "local", "broad")]
        assert list(map(sum, zip(*spatial))) == list(map(sum, temporal))
        assert 6*sum(map(sum, temporal)) + row["trailing_pairs"] == shot["frames"] - 1
        changes = row["quiet_changes"]
        assert sum(row["thumbnail_quiet_span"][1:]) == len(changes)
        assert sum(x > 0 for _, x, _ in changes) == sum(spatial[0][1:])
        assert len({end for end, _, _ in changes}) == len(changes)
        assert all(0 < end < shot["frames"] and end % 6 == 0 and 0 <= x <= span
                   for end, x, span in changes)
