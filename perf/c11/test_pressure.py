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


def test_transfer_aligns_demand_not_attempts():
    from perf.c11.pressure import transfer_counts
    def views(a, b):
        return [(a, 0, b, 1, 0, 0)] * 8
    first = {10: views(999, 999), 11: views(2, 0), 12: views(3, 2)}
    last = {11: views(5, 1), 12: views(15, 0)}
    report = transfer_counts(first, last)
    assert report["paired_views"] == 16
    assert report["pools"]["nodes"]["ratio_of_totals"] == 4
    assert report["pools"]["nodes"]["ratio_to_area_scaling"] == 4/144
    assert report["pools"]["tail32"]["only_320"] == 8
    assert report["pools"]["tail32"]["only_4k"] == 8
    assert report["pools"]["tail512"]["ratio_of_totals"] is None
    with pytest.raises(ValueError):
        transfer_counts({11: views(1, 1)}, last)


def test_metal_diagnostic_cannot_hide_a_lost_step_or_change_a_digit():
    from perf.c11.pressure import accepted
    view = "32,1,4,0,0,0,;"
    log = "accepted frame=7 steps=" + view*8
    msg = "[gpu][metal] delivery: 5 delivered in the last 60.1 s, through serial 5; 1 outstanding\n"
    frames = {7: {(0, 0): {"pools": (32, 1, 4, 0, 0, 0)}}}
    assert accepted(log.replace("32", "3" + msg + "2", 1), frames)[7][0][0] == 32
    for bad in (log[:-len(view)], log.replace("32", "42", 1), log+"\n"+log, ""):
        with pytest.raises(ValueError):
            accepted(bad, frames)


def test_measured_movers_are_not_an_area_scaled_pressure_load():
    import json
    from pathlib import Path
    from perf.c11.pressure import transfer_counts

    rows = [json.loads(s) for s in Path(__file__).with_name("movers.jsonl").read_text().splitlines()]
    assert [row["frame"] for row in rows] == list(range(195, 211))
    small, large = ({r["frame"]: r[key] for r in rows} for key in ("low", "high"))
    out = transfer_counts(small, large)
    assert out["paired_views"] == 128
    assert out["pools"]["tail128"]["only_320"] == 69
    assert out["pools"]["tail128"]["total_4k"] == 148
    assert out["pools"]["nodes"]["ratio_of_totals"] == pytest.approx(62.585, abs=.001)


def test_transfer_error_does_not_cancel_opposite_misses_or_leak_frames():
    from perf.c11.pressure import predict

    def pair(frame, low, high):
        def demand(n):
            return [[n, 2, 0, 0, 0, 0] for _ in range(8)]
        return dict(frame=frame, low=demand(low), high=demand(high))

    old = [pair(1, 1, 1), pair(2, 3, 7)]
    new = [pair(3, 2, 1), pair(4, 2, 7)]
    out = predict(old, new)
    p = out["nodes"]
    assert p["predicted_total"] == p["observed_total"] == 64
    assert p["absolute_error_over_demand"] == .75
    assert p["underpredicted_views"] == 8
    assert out["tail512"]["predicted_total"] is None
    assert out["tail512"]["absolute_error_over_demand"] is None
    for malformed in (old, new * 2, [dict(new[0], low=new[0]["low"][:7])]):
        with pytest.raises(ValueError):
            predict(old, malformed)


def test_repeat_is_a_control_not_an_extra_validation_sample():
    from perf.c11.pressure import replication
    report = replication()
    assert report["paired_views"] == 96
    assert report["pools"]["tail128"]["total_4k"] == 72
    assert report["prediction"]["tail128"]["predicted_total"] == pytest.approx(42820 * 148 / 30639)
    assert report["prediction"]["tail128"]["absolute_error_over_demand"] > 1
