"""The chapter draw must stay intact, including tiny or almost-static shots."""
import hashlib
import json
from pathlib import Path

import pytest


def test_digest_binds_each_movie_and_actual_decode_length(tmp_path):
    from perf.c11.panel import motion
    import subprocess
    path = tmp_path/"movie.mp4"
    subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-f", "lavfi", "-i",
                    "color=c=black:s=1920x1080:r=30", "-frames:v", "8",
                    "-c:v", "mpeg4", "-threads", "1", path], check=True)
    shot = dict(frames=8, movie_sha256=hashlib.sha256(path.read_bytes()).hexdigest())
    row = motion.measure(path, shot)
    assert row["native_pairs"] == [7, 0, 0]
    assert row["equal_y_pairs"] == 7 and row["trailing_pairs"] == 1
    assert row["thumbnail_quiet_span"] == [1, 0, 0]
    with pytest.raises(ValueError):
        motion.measure(path, dict(shot, frames=7))
    with pytest.raises(ValueError):
        motion.measure(path, dict(shot, movie_sha256="a"*64))


def test_draw_includes_untagged_and_never_substitutes_other_splits():
    from perf.c11.panel import motion
    chapters = motion.chapters()
    assert len(chapters) == 53 and sum(len(c["shots"]) for c in chapters) == 106
    assert sum(not s["tags"] for c in chapters for s in c["shots"]) == 42
    assert not any(c["project"].startswith("amc10") for c in chapters)


def test_totals_use_the_actual_chapter_weights_and_exact_sampling_variance():
    from perf.c11.panel import motion
    # With a census, use all four and three movies respectively to
    # compute design risk, not just the observed pair in each chapter.
    groups = [[(1, 2), (2, 4), (3, 6), (4, 8)], [(1, 2), (3, 6), (2, 4)]]
    result = motion.study(groups, [(0, 1), (0, 2)], prior=.5)
    assert result["actual"] == 16
    assert result["expanded"] == 10.5
    assert result["expansion_sd"] == pytest.approx((4*5/3 + 1.5)**.5)
    assert result["adjusted"] == 16 and result["adjusted_sd"] == 0


def test_chapter_error_excludes_the_two_movies_that_informed_the_prediction():
    from perf.c11.panel import motion
    # Each chapter's pair predicts the rest of its own chapter perfectly.
    # Transferring the other chapter's rate gets both wrong by 8.
    groups = [[(1, 10), (2, 20), (1, 10)], [(9, 10), (18, 20), (9, 10)]]
    result = motion.study(groups, [(0, 1), (0, 1)], prior=.25)
    assert result["remaining"] == 10
    assert result["pair_abs_error"] == 0
    assert result["outside_abs_error"] == pytest.approx(16)


def test_mismatched_shots_are_not_accepted_even_with_right_population_size():
    from perf.c11.panel import motion
    rows = motion.load()
    assert len(rows) == 632
    for changed in (rows[1:], rows[:-1]+rows[:1], [dict(rows[0], movie_sha256="0"*64), *rows[1:]]):
        with pytest.raises(ValueError):
            motion.summarize(changed)


def test_complete_census_reproduces_both_prior_panels_and_conserves_intervals():
    from perf.c11.panel import motion
    rows = motion.load()
    result = motion.summarize(rows)
    assert result["sampled"] == 106 and result["shared"] == 0
    assert result["port_coverage"]["movies"] == 7
    assert result["port_coverage"]["sampled"] == 0
    assert result["port_coverage"]["native"]["pairs"] == 11962
    assert result["population"]["pairs"] == 1122487 - 632
    old = [json.loads(line) for line in Path(__file__).with_name("cadence.jsonl").read_text().splitlines()]
    for feature in old:
        measured, = [r for r in rows if (r["project"], r["scene"]) == (feature["project"], feature["scene"])]
        assert all(measured[k] == v for k, v in feature.items())
    for row in rows:
        assert 6*sum(map(sum, row["native_to_span"])) + row["trailing_pairs"] == sum(row["native_pairs"])
        assert len(row["quiet_changes"]) == sum(row["thumbnail_quiet_span"][1:])
        assert row["equal_y_pairs"] <= row["native_pairs"][0]


def test_extreme_shots_count_once_and_do_not_displace_the_random_pair():
    from perf.c11.panel import motion
    from perf.c11.panel.sample import Shot
    from perf.c11.panel.population import draw
    project = "calcab-u1c01-x"
    shots = [Shot(project, c, 0, 1, ()) for c in "ABCDE"]
    first = draw(shots)[project][0].scene
    group = {s.scene: {"broad": 200 if s.scene == first else 3, "pairs": 500} for s in shots}
    design = motion.augment({project: group}, 1)
    assert design["fixed"] == [[project, first]]
    assert len(design["pairs"][project]) == 2 and first not in design["pairs"][project]
    assert design["broad"] == dict(expanded=212, expansion_sd=0)
    assert design["pairs_total"] == dict(expanded=2500, expansion_sd=0)
    with pytest.raises(ValueError):
        motion.augment({project: group}, 4)


def test_topup_is_disjoint_and_original_unfiltered_draw_is_preserved():
    from perf.c11.panel import motion
    result = motion.summarize(motion.load())
    design = result["augmented"]
    fixed = set(map(tuple, design["fixed"]))
    pairs = {(p,s) for p, names in design["pairs"].items() for s in names}
    old = {(c["project"],s["scene"]) for c in motion.chapters() for s in c["shots"]}
    assert len(fixed) == 10 and len(pairs) == 106
    assert not fixed & pairs and old <= fixed | pairs


def test_same_budget_control_allocates_an_extra_draw_to_largest_chapter():
    from perf.c11.panel import motion
    # Of two chapters the first is larger; n=3 instead of n=2 there.
    groups = {"a": {i: {"y": y} for i, y in enumerate([0, 1, 2, 3])},
              "b": {i: {"y": y} for i, y in enumerate([0, 1, 2])}}
    assert motion.control_sd(groups, "y", 1) == pytest.approx((4/3*5/3 + 1.5)**.5)
