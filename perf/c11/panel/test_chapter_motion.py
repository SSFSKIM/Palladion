"""Native decoded transitions, keeping chroma and short blocks."""
import os
from pathlib import Path
import subprocess

import pytest


@pytest.mark.skipif(not os.getenv("C11_CHAPTER_MOTION"), reason="opt-in native motion decoder")
def test_native_probe_handles_overlaps_thresholds_and_partial_tile():
    # Three frames: Cr only, then Cb overlapping one Y and touching another tile.
    probe = Path(os.environ["C11_CHAPTER_MOTION"]).resolve(strict=True)
    n = 1920*1080
    a = bytearray([100])*(n*3//2)
    b = a.copy()
    b[-1] -= 16
    c = b.copy()
    c[n] += 16
    c[1921] -= 17
    c[32] += 16
    c[64] -= 15
    raw = a + b + c
    result = subprocess.run([probe, "--raw"], input=raw, capture_output=True, check=True)
    assert result.stdout.splitlines() == [b"0 4 0 1", b"2 5 2 2"]
    assert subprocess.run([probe, "--raw"], input=raw[:-1], capture_output=True).returncode


def test_boundaries_keep_transition_from_the_previous_block():
    from perf.c11.panel.chapter_motion import blocks
    raw = [b"0 0 0 0"]*299 + [b"0 20736 0 21", b"20735 20735 22 22"]
    assert blocks(raw, 302) == [
        [300, 0, 0, 0, 0, 1, 1, 20736, 21],
        [1, 1, 0, 20735, 22, 1, 0, 20735, 22]]
    for bad in [raw[:-1], raw+raw[:1], raw[:-1]+[b"4 3 1 1"], raw[:-1]+[b"1 1 0 1"]]:
        with pytest.raises(ValueError):
            blocks(bad, 302)


def test_pool_scenes_by_opportunities_and_chapter_errors_equally():
    from perf.c11.panel.chapter_motion import forecast, baseline
    s = baseline([dict(project="a", native_pairs=[1, 1, 0]),
                  dict(project="b", native_pairs=[2, 1, 3]),
                  dict(project="missing", native_pairs=[0, 0, 80])], {"a", "b"})
    assert s == dict(pairs=8, y_active=5, y_broad=3)
    result = forecast(s, [dict(pairs=4, y_active=2, y_broad=0), dict(pairs=12, y_active=9, y_broad=3)])
    assert result["y_active"]["signed_total_error"] == pytest.approx(-1/11)
    assert result["y_broad"]["signed_total_error"] == 1
    assert result["y_broad"]["chapter_mean_abs_rate_error"] == .25
    assert forecast(s, [dict(pairs=3, y_active=3, y_broad=0)])["y_broad"]["signed_total_error"] is None


def test_no_credit_for_swapped_missing_or_short_chapters():
    from perf.c11.panel.chapter_motion import bind
    def chapter(project):
        return dict(project=project, final=dict(sha256="s"+project, video=dict(frames=302)))
    block = [300]+[0]*8
    a, b = [dict(project=p, sha256="s"+p, blocks=[block, [1]+[0]*8]) for p in "ab"]
    roster = list(map(chapter, "ab"))
    assert bind([a, b], roster)["b"]["pairs"] == 301
    for bad in ([b, a], [a], [a, b, b], [a, dict(b, sha256="sa")], [a, dict(b, blocks=[block])]):
        with pytest.raises(ValueError):
            bind(bad, roster)


def test_pick_by_rate_then_counts_and_keep_overlapping_roles():
    from perf.c11.panel.chapter_motion import coverage
    data = {p: dict(pairs=n, active=a, y_active=y, broad=b)
            for p, n, a, y, b in [("z", 10, 6, 0, 2), ("b", 5, 4, 2, 2),
                                  ("a", 20, 10, 9, 1), ("d", 30, 2, 0, 0)]}
    assert coverage(data) == dict(typical="a", broad="b", extra="z")
    assert coverage({"a": data["a"]}) == dict(typical="a", broad="a", extra="a")


def test_transfer_leaves_all_unseen_chapters_out_of_calibration():
    from perf.c11.panel.chapter_motion import report
    scene = dict(project="math-one", native_pairs=[90, 9, 1])
    rows, roster = [], []
    for p, active, broad in [("math-one", 10, 1), ("math-two", 20, 2), ("physics-one", 100, 10)]:
        roster.append(dict(project=p, final=dict(video=dict(frames=1801), sha256=p), decision="passed"))
        rows.append(dict(project=p, sha256=p,
                         blocks=[[300, active, broad, 30000*broad, active*40,
                                  active*2, broad, 30000*broad+4*active, active*41]]*6))
    result = report(rows, roster, [scene])
    assert result["scenes_to_masters"]["y_active"]["predicted"] == 180
    assert result["transfer"]["math"]["active"]["signed_total_error"] == -.5
    assert result["transfer"]["physics"]["y_broad"]["signed_total_error"] == -.9
    assert result["transfer"]["remaining"]["broad"]["actual"] == 72
    assert result["excerpts"]["tiles"]["total"] == 130*41*6


def test_directory_bias_counts_each_chapter_once_even_with_partial_movies():
    from perf.c11.panel.chapter_motion import directory_bias
    base = {"a": dict(old=[["A", True]]), "b": dict(old=[]), "c": dict(old=[["C", False]])}
    values = {p: dict(pairs=n, active=n//2, broad=n//4, tiles=n, area=n,
                      y_active=n//2, y_broad=n//4, y_tiles=n, y_area=n) for p, n in zip("abc", [40, 80, 120])}
    result = directory_bias(values, base)
    assert result["present"]["totals"]["pairs"] == 160
    assert result["absent"]["totals"]["pairs"] == 80
    with pytest.raises(ValueError):
        directory_bias(values, {"a": base["a"], "b": base["b"]})


def test_offline_census_preserves_the_master_and_scene_denominators():
    from perf.c11.panel import chapter_motion as c, masters, motion, scene_roster
    result = c.report(c.load(), masters.load(), motion.load())
    assert result["calibration"]["n"] == 51
    assert result["excerpts"]["pairs"] == 2940915-155
    assert result["passed"]["n"] == 149
    assert result["all"]["n"] == 155
    assert c.directory_bias(result["chapters"], scene_roster.load())["absent"]["n"] == 35
    for field in ("active", "broad", "tiles"):
        assert result["excerpts"][field]["total"] == result["all"]["totals"][field]
