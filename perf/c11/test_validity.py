"""Predictions must be part of the frozen plan before holdout timings exist."""
import json
import pytest

from perf.c11 import evidence
from perf.c11.test_evidence import case, sha, trial


def film(name, split="development", **kw):
    return case(**dict(dict(name=name, workload=name, split=split, project=name, origin=name, family="math",
                            asset_family=name, input_sha256=sha(name), rate=[60, 1], clock="python-to-close"), **kw))


def training():
    p, rows = trial(cases=[film("a"), film("b"), film("c")])
    for r in rows:
        cost = {"a": (120, 60), "b": (120, 90), "c": (6000, 12000)}[r["case"]["name"]]
        r["wall_ns"] = cost[r["arm"] == "after"]
    return p, rows


def target():
    return trial(cases=[film("d", "holdout"), film("e", "holdout", frames=120)])[0]["spec"]


def measured(plan):
    # Reuse the test producer, preserving its actual provenance but not training results.
    rows = trial(**plan["spec"])[1]
    for r in rows:
        r["sitting"] = "holdout"
        r["committed"] = r["case"]["frames"]
        r["wall_ns"] = {"d": (100, 120), "e": (240, 180)}[r["case"]["name"]][r["arm"] == "after"]
    return rows


def test_frozen_choice_and_regret_do_not_weight_frames_as_independent_projects():
    from perf.c11 import validity
    frozen = validity.freeze(*training(), target())
    assert frozen["spec"]["forecast"]["times_ns"] == {
        "d": {"before": 120, "after": 90}, "e": {"before": 240, "after": 180}}
    rows = measured(frozen)
    result = validity.score(*training(), frozen, rows)
    assert result["projects"] == 2 and result["correct"] == 1 and result["decided"] == 2
    assert result["regret_ns"] == 20
    assert result["by_project"]["d"]["regret_ns"] == 20
    assert result["by_project"]["e"]["regret_ns"] == 0
    assert result["arms"]["before"]["wape"] == pytest.approx(20/340)
    assert result["arms"]["after"]["wape"] == pytest.approx(30/300)
    assert result["arms"]["before"]["project_mape"] == pytest.approx(.1)
    assert result["arms"]["before"]["project_mape_interval"] == pytest.approx([0, .2])
    assert validity.score(*training(), frozen, rows) == result


def test_cli_binds_holdout_rows_to_the_predeclared_estimate(tmp_path):
    from perf.c11.test_bench import command
    plan, rows = training()
    train, spec, out = tmp_path/"train", tmp_path/"test.json", tmp_path/"frozen"
    train.mkdir()
    (train/"plan.json").write_text(json.dumps(plan))
    (train/"observations.jsonl").write_text("".join(json.dumps(r)+"\n" for r in rows))
    spec.write_text(json.dumps(target()))
    receipt = command("forecast", train, spec, out)
    frozen = json.loads((out/"plan.json").read_text())
    assert evidence.digest(frozen) == receipt["plan_sha256"]
    command("forecast", train, spec, out, expect=2)
    path = out/"observations.jsonl"
    path.write_text("".join(json.dumps(r)+"\n" for r in measured(frozen)))
    assert command("score", train, out)["regret_ns"] == 20
    path.write_text("".join(json.dumps(r)+"\n" for r in measured(evidence.make_plan(target()))))
    command("score", train, out, expect=2)


def test_no_scoring_partial_runs_retuned_or_moved_predictions():
    from perf.c11 import validity
    frozen = validity.freeze(*training(), target())
    rows = measured(frozen)
    for values in (rows[:-1], [dict(r, binary=sha("new")) for r in rows], [dict(r, driver="new") for r in rows]):
        with pytest.raises(ValueError):
            validity.score(*training(), frozen, values)
    frozen["spec"]["forecast"]["times_ns"]["d"]["before"] = 100
    for r in rows:
        r["plan_sha256"] = evidence.digest(frozen)
    with pytest.raises(ValueError):
        validity.score(*training(), frozen, rows)


@pytest.mark.parametrize("changed", [
    dict(project="a"), dict(origin="a"), dict(origin="e"), dict(asset_family="a"),
    dict(input_sha256=sha("b")), dict(steps=1), dict(extent=[320, 180]), dict(split="development"),
    dict(family="illustration"), dict(clock="submit-to-finish"), dict(suite="adversarial")])
def test_no_leakage_missing_strata_or_duplicate_origin(changed):
    from perf.c11 import validity
    spec = target()
    spec["cases"][0].update(changed)
    with pytest.raises(ValueError):
        validity.freeze(*training(), spec)


def test_equal_forecasts_use_control_even_after_sorted_json_round_trip():
    from perf.c11 import validity
    train, costs = training()
    for row in costs:
        row["wall_ns"] = 120
    plan = validity.freeze(train, costs, target())
    reordered = json.loads(json.dumps(plan, sort_keys=True))
    assert evidence.digest(reordered) == evidence.digest(plan)
    scored = validity.score(train, costs, reordered, measured(plan))
    assert scored["decided"] == 0 and scored["regret_ns"] == 60
    assert all(r["choice"] == "before" for r in scored["by_project"].values())


def test_ties_are_not_wins_and_single_project_has_no_interval():
    from perf.c11 import validity
    spec = target()
    spec["cases"].pop()
    frozen = validity.freeze(*training(), spec)
    rows = measured(frozen)
    for r in rows:
        r["wall_ns"] = 100
    result = validity.score(*training(), frozen, rows)
    assert result["decided"] == result["correct"] == 0 and result["ranking_accuracy"] is None
    assert result["arms"]["after"]["project_mape_interval"] is None
