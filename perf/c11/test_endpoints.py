"""Replay the compact receipts without rendering or new attestation."""
import json
from pathlib import Path

import pytest

from perf.c11 import endpoints

ROOT = Path(__file__).parent


def test_actual_receipts_include_both_closes_all_holds_and_separate_probes():
    records = endpoints.replay()
    assert sum(v["takes"] for r in records.values() for v in r["routes"].values()) == 42
    # All positions, including the 227 adjacent holds per file; not
    # distinct keys, a mean of rates, or the independent verify probe.
    cue = records["cue-run"]
    score = json.loads((ROOT/"cue-run/score.json").read_bytes())
    for arm, elapsed in score["both"]["elapsed_ns"].items():
        route = cue["routes"][arm]
        assert route["positions"] == 3972
        assert route["file_ns"] == elapsed
        assert route["file_positions_per_s"] == pytest.approx(3972e9 / elapsed)
    assert cue["validation"]["first"]["held_changes"] == 227
    for name, item in records.items():
        for route in item["routes"].values():
            assert 0 < route["encode_ns"] < route["file_ns"]
        assert item["probe"]["verified_ns"] > item["probe"]["file_ns"]
    # A four-take median of mirrored means is the arithmetic mean.
    cube = json.loads((ROOT/"cube4k/score.json").read_bytes())
    for arm, observed in zip(["redraw", "write-cache"], cube["historical"]["both"]["observed_ns"], strict=True):
        assert records["cube4k/2160"]["routes"][arm]["file_ns"] == 4 * observed


@pytest.mark.parametrize("error", ["lost", "reordered", "short", "other_probe", "other_frames"])
def test_incomplete_or_mixed_delivery_is_not_a_faster_rate(error):
    folder = ROOT/"cube4k/1080"
    r = json.loads((folder/"receipt.json").read_bytes())
    if error == "lost":
        r["takes"].pop()
    elif error == "reordered":
        r["takes"].reverse()
    elif error == "short":
        r["takes"][0]["files"][1]["sources"]["reused"] -= 1
    elif error == "other_probe":
        r["verification"]["file_sha256"] = r["versions"]["edit"]["clip"]["review_clip_sha256"]
    elif error == "other_frames":
        folder = ROOT/"cube4k/2160"
    with pytest.raises(ValueError):
        endpoints.summarize(r, (folder/"frames.json.gz").read_bytes())
