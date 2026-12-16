"""One development shot, three real sizes; artificial times in these tests."""
import pytest

from perf.c11 import revision, screen
from perf.c11.test_evidence import sha, trial


def at(height, ns):
    spec = revision.spec("mini", "vertex_form", "master-1080p", height=height)
    plan, rows = trial(**spec)
    for r in rows:
        write = r["arm"] == "write-cache"
        r.update(committed=522, first_ns=ns + (100 if write else 0), wall_ns=ns//2 + (50 if write else 0),
                 validated_run=f"v{height}", quiet_run=f"t{height}", hold=f"t{height}", sitting=str(height),
                 commit=sha(height)[:40], files=[])
        for phase in ("first", "edit"):
            r["files"].append(dict(committed=522, drained=True, cache=write, readbacks=487 if write else 0,
                                   sources=dict(rendered=487, reused=35), preset_key=sha(height), codec="hevc",
                                   package_hash=sha(phase), decoded_sha256=sha((height, phase)),
                                   extent=spec["cases"][0]["extent"], rate=[60, 1], preset="master-1080p",
                                   sink="hardware", render_epoch=sha("epoch")))
    return plan, rows


def test_forecasts_charge_all_takes_then_price_the_miss_at_native_4k():
    low, mid, high = at(720, 180), at(1080, 200), at(2160, 400)
    mid[1][-2]["first_ns"] += 80  # redraw outlier; mean is 220, not 200
    forecast = screen.size_forecast(low, mid)
    assert forecast["predicted_ns"]["redraw.first"] == {"area": 880, "affine": 436}
    assert forecast["predicted_ns"]["write-cache.edit"] == {"area": 600, "affine": 204}
    score = screen.size_score(low, mid, forecast, high)
    assert score["error"]["redraw.first"]["affine"] == pytest.approx(.09)
    assert score["error"]["redraw.first"]["area"] == pytest.approx(1.2)
    assert score["observed"]["times_ns"]["redraw.first"] == [400]*4
    forecast["predicted_ns"]["redraw.first"]["affine"] = 400
    with pytest.raises(ValueError):
        screen.size_score(low, mid, forecast, high)


def test_policy_cost_includes_the_first_write_and_scores_the_wrong_decision():
    low, mid, high = at(720, 400), at(1080, 600), at(2160, 1000)
    for pair in (low, mid):
        for r in pair[1]:
            if r["arm"] == "write-cache":
                r["wall_ns"] -= 200  # saves 150 on the edit, costs 100 on the original
    # The cache still saves 50 on the 4K edit alone, but costs 50 over both.
    for r in high[1]:
        if r["arm"] == "write-cache":
            r["wall_ns"] -= 100
    score = screen.size_score(low, mid, screen.size_forecast(low, mid), high)
    small, medium, large = score["one_edit"]
    assert small["break_even_probability"] == medium["break_even_probability"] == pytest.approx(2/3)
    assert large["break_even_probability"] is None
    assert large["extra_original_ns"] == 100 and large["saved_edit_ns"] == 50
    assert large["total_ns"] == {"redraw": 1500, "write-cache": 1550}
    for method in ("area", "affine"):
        decision = score["predicted_policy"][method]
        assert decision["choice"] == "write-cache" and decision["regret_ns"] == 50


def test_do_not_select_a_policy_from_a_tie_or_nonpositive_time():
    low, mid, high = at(720, 800), at(1080, 400), at(2160, 1000)
    for r in mid[1]:
        if r["arm"] == "write-cache":
            r["wall_ns"] -= 150
    decisions = screen.size_score(low, mid, screen.size_forecast(low, mid), high)["predicted_policy"]
    assert decisions["affine"]["choice"] is None and decisions["affine"]["regret_ns"] is None
    assert decisions["area"]["choice"] is None and decisions["area"]["regret_ns"] is None


def test_equal_totals_stay_tied_when_the_split_between_files_changes():
    low, mid, high = at(720, 400), at(1080, 601), at(2160, 1000)
    for pair, first, edit in ((low, 500, 100), (mid, 704, 197)):
        for r in pair[1]:
            if r["arm"] == "write-cache":
                r.update(first_ns=first, wall_ns=edit)
    result = screen.size_score(low, mid, screen.size_forecast(low, mid), high)
    assert result["predicted_policy"]["affine"]["choice"] is None


def test_no_cherry_picking_away_an_inverted_slope():
    p = screen.size_forecast(at(720, 400), at(1080, 200))
    assert p["predicted_ns"]["redraw.first"]["affine"] == -880
    assert "redraw.first" in p["negative_slope_or_intercept"]


@pytest.mark.parametrize("change", ["binary", "boot", "extent", "package_hash", "missing", "quiet_run"])
def test_refuse_mismatched_jobs_even_on_the_same_named_shot(change):
    low, mid, high = at(720, 180), at(1080, 200), at(2160, 400)
    forecast = screen.size_forecast(low, mid)
    if change == "missing":
        high[1].pop()
    for r in high[1]:
        if change in ("binary", "boot"):
            r[change] = sha("changed")
        elif change == "quiet_run":
            r.update(quiet_run="t1080", hold="t1080")
        elif change in ("extent", "package_hash"):
            r["files"][1][change] = [1920, 1080] if change == "extent" else sha("wrong edit")
    with pytest.raises(ValueError):
        screen.size_score(low, mid, forecast, high)
