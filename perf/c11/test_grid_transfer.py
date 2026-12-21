"""Small-grid ranking must be judged on the same cases as the native ranking."""
import pytest


def test_tie_on_the_proxy_does_not_count_as_a_correct_prediction():
    from perf.c11.grid_transfer import regret
    assert regret({"a": 1, "b": 1}, {"a": 2, "b": 3}) == {"status": "undecided", "extra": None}
    assert regret({"a": 1, "b": 0}, {"a": 2, "b": 2}) == {"status": "tied", "extra": 0}
    assert regret({"a": 1, "b": 0}, {"a": 2, "b": 3}) == {"status": "wrong", "extra": 1}
    with pytest.raises(ValueError):
        regret({"a": 0, "b": 1}, {"a": 1})


def test_sample_one_position_from_each_third_and_keep_repeated_keys():
    from perf.c11.grid_transfer import positions
    for n in range(3, 20):
        frames = positions("test", n)
        assert len(frames) == 3 and all(i*n//3 <= f < (i+1)*n//3 for i, f in enumerate(frames))
    with pytest.raises(ValueError):
        positions("test", 2)


def test_no_paired_frame_after_refusal_and_no_silent_dropped_extent():
    from perf.c11.grid_transfer import compare, regret
    grid = {180: {"a": 1, "b": 2}, 1080: {"a": 3, "b": 1}, 2160: {"a": 4, "b": 2}}
    assert [regret(*r)["extra"] for r in compare(grid)] == [2, 2, 0]
    for missing in grid:
        with pytest.raises(ValueError):
            compare({k: v for k, v in grid.items() if k != missing})
        assert compare(grid | {missing: None}) is None


def test_each_origin_gets_one_vote_and_static_control_has_same_denominator():
    from perf.c11.grid_transfer import summarize
    rows = [
        ("x", "a", 0, {"hybrid64": 1, "b": 0}, {"hybrid64": 1, "b": 3}),
        ("x", "b", 0, {"hybrid64": 1, "b": 0}, {"hybrid64": 1, "b": 5}),
        ("y", "c", 0, {"hybrid64": 1, "b": 0}, {"hybrid64": 3, "b": 0}),
        ("y", "c", 1, {"hybrid64": 0, "b": 0}, {"hybrid64": 99, "b": 0}),
    ]
    result = summarize(rows)
    assert result["status"] == {"wrong": 2, "right": 1, "undecided": 1}
    assert result["extra_mean"] == 2 and result["fixed_extra_mean"] == 1
    assert result["origin_extra_mean"] == result["origin_fixed_extra_mean"] == 1.5
    assert result["worst"]["shot"] == "b" and result["worst"]["extra"] == 4
    # Removing x leaves y, where proxy beats fixed by three; removing
    # y leaves x, where the fixed mode wins by three.
    assert result["drop_one_origin_delta"] == [-3, 3]
    assert result["origins_with_misses"] == 1
    assert summarize(rows[2:])["drop_one_origin_delta"] is None


def test_report_rejects_a_second_position_in_place_of_a_refused_frame():
    from perf.c11.grid_transfer import report, load
    data = load()
    result = report(data)
    assert result["positions"] == 54 and result["comparable"] == 53
    assert result["origins"] < result["shots"]
    for points in result["pairs"].values():
        for stats in points.values():
            assert sum(stats["status"].values()) == 53
    bad = next(r for r in data["shots"] if r["name"] == "tetrahedron")
    bad["samples"][-1] = bad["samples"][0]
    with pytest.raises(ValueError):
        report(data)
