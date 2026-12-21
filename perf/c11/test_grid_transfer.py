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
    from perf.c11.grid_transfer import compare
    grid = {180: {"a": 1, "b": 2}, 1080: {"a": 3, "b": 1}, 2160: {"a": 4, "b": 2}}
    assert [r["extra"] for r in compare(grid)] == [2, 2, 0]
    for missing in grid:
        with pytest.raises(ValueError):
            compare({k: v for k, v in grid.items() if k != missing})
        assert compare(grid | {missing: None}) is None
