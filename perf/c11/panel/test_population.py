"""A tag-only sample cannot represent a chapter's untagged shots."""
import json
from pathlib import Path

import pytest

from perf.c11.panel import sample


def test_chapter_draw_does_not_depend_on_tag_eligibility_or_input_order():
    from perf.c11.panel import population
    a, b = "calcab-u1c01-x", "linalg-u2c02-y"
    pool = [sample.Shot(p, name, 1, 12, ()) for p in (a, b) for name in "ABCD"]
    unfiltered = population.draw(pool)
    assert unfiltered == population.draw(pool[::-1])
    for project in (a, b):
        assert len(set(unfiltered[project])) == 2
        assert all(s.project == project for s in unfiltered[project])
    tagged = [sample.Shot(s.project, s.scene, 99, 3, ("plot",)) for s in pool]
    assert [[s.scene for s in population.draw(tagged)[p]] for p in (a, b)] == [
        [s.scene for s in unfiltered[p]] for p in (a, b)]
    with pytest.raises(ValueError):
        population.draw(pool + pool[:1])
    with pytest.raises(ValueError):
        population.draw(pool + [sample.Shot("amc10-u1c01-z", "A", 1, 1, ())])


def test_chapter_expansion_uses_population_weights_and_finite_sampling_variance():
    from perf.c11.panel import population
    # Chapter of two sampled completely (zero sampling variance). For the
    # chapter of four: mean 20, sample variance 200, expansion variance 800.
    assert population.estimate([(2, [1, 5]), (4, [10, 30])]) == pytest.approx((86, 800**.5))
    with pytest.raises(ValueError):
        population.estimate([(4, [10])])
    with pytest.raises(ValueError):
        population.estimate([(2, [1, 5, 9])])


def test_frozen_summary_never_silently_excludes_a_chapter_or_repeats_a_port():
    from perf.c11.panel import population
    rows = list(map(json.loads, Path(__file__).with_name("population.jsonl").read_text().splitlines()))
    result = population.summary(rows)
    assert result["selected"] == 106 and result["selected_untagged"] == 42
    assert result["population"]["frames"] == 1122487
    assert result["estimated_total_frames"] == 1134221.5
    for partial in [rows[:-1], rows[:-1] + [rows[0]]]:
        with pytest.raises(ValueError):
            population.summary(partial)
    rows[0]["shots"][1] = rows[0]["shots"][0]
    with pytest.raises(ValueError):
        population.summary(rows)


def test_development_inventory_ignores_holdout_even_when_not_parseable(tmp_path):
    projects = ["calcab-u1c01-a", "amc10-u1c01-b"]
    (tmp_path / "index.json").write_text(json.dumps([dict(id=p) for p in projects]))
    for p in projects:
        folder = tmp_path / p / "source"
        (folder / sample.MOVIES).mkdir(parents=True)
        (folder / sample.MOVIES / "A.mp4").touch()
        code = "class A:\n    def body(self): pass" if p == projects[0] else "invalid {"
        (folder / "scenes.py").write_text(code)
    assert [s.project for s in sample.inventory(tmp_path, split="development")] == [projects[0]]
