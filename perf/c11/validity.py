"""Freeze a simple cost model before collecting holdouts; judge its decisions per project."""
from collections import defaultdict
import random
from statistics import mean, median

if __package__:
    from . import evidence
else:
    import evidence

require = evidence.require
IDS = ("name", "workload", "project", "split", "origin", "asset_family", "input_sha256", "frames")


def _cell(case):
    # Do not transport a fit across resolutions, clocks, quality settings, budgets or families.
    return evidence.digest({k: v for k, v in case.items() if k not in IDS})


def _validate(train, target):
    require(len(train["arms"]) == 2 and "forecast" not in train and "forecast" not in target,
            "need one fresh two-arm forecast")
    require(all(train.get(k) == target.get(k) for k in ("host", "mode", "arms", "seeds", "repetitions")),
            "different experiment")
    seen = set()
    for spec, split in ((train, "development"), (target, "holdout")):
        for case in spec["cases"]:
            evidence._text(case, "origin asset_family family clock")
            require(case["split"] == split and case["suite"] in ("production", "representative")
                    and case["endpoint"] == "file" and "requests" not in case
                    and case["cache"] != "cold-then-revise", "expected complete single-file production cases")
            require(len(case["rate"]) == 2 and all(evidence._positive(n) for n in case["rate"]), "missing rate")
            for field in ("name", "project", "origin", "asset_family", "input_sha256"):
                key = (field, case[field])
                require(key not in seen, f"repeated {field}: use one independent project per case")
                seen.add(key)


def _read(plan, rows):
    result = evidence.judge(plan, rows)
    require(not result["gaps"] and all(p["provenance"] == "implementation" for p in result["comparisons"]),
            "need every planned implementation pair")
    environments = {(r["device"], r["driver"], r["boot"]) for r in rows}
    require(len(environments) == 1, "different device, driver or boot")
    pins = {(r["arm"], r["seed"], r["commit"], r["binary"]) for r in rows}
    return result, (environments, pins)


def freeze(plan, rows, target):
    evidence.make_plan(target)
    _validate(plan["spec"], target)
    training, _ = _read(plan, rows)
    cells = defaultdict(list)
    for pair in training["comparisons"]:
        c = pair["case"]
        cells[_cell(c)].append([pair[k]/c["frames"] for k in ("control_ns", "candidate_ns")])
    predictions = {}
    for case in target["cases"]:
        samples = cells[_cell(case)]
        require(samples, "no matching development family and settings")
        predictions[case["name"]] = {arm: case["frames"]*median(s[i] for s in samples)
                                     for i, arm in enumerate(target["arms"])}
    forecast = dict(model="median-project-cost-per-position/1", training_plan=evidence.digest(plan),
                    training_rows=evidence.digest(rows), times_ns=predictions)
    return evidence.make_plan(dict(target, forecast=forecast))


def _interval(values):
    # The fitted model is fixed. Resample whole evaluation projects, not positions or takes.
    if len(values) < 2:
        return None
    rng = random.Random(11)
    means = sorted(mean(rng.choices(values, k=len(values))) for _ in range(2000))
    return [means[49], means[1949]]


def score(plan, rows, frozen, observations):
    target = {k: v for k, v in frozen["spec"].items() if k != "forecast"}
    require(evidence.digest(freeze(plan, rows, target)) == evidence.digest(frozen), "forecast changed")
    report, pins = _read(frozen, observations)
    _, training_pins = _read(plan, rows)
    require(pins == training_pins, "different machine, boot or implementation")
    arms = target["arms"]
    projects = {}
    errors = defaultdict(list)
    for pair in report["comparisons"]:
        case = pair["case"]
        pred = frozen["spec"]["forecast"]["times_ns"][case["name"]]
        actual = dict(zip(arms, (pair["control_ns"], pair["candidate_ns"]), strict=True))
        for arm in arms:
            errors[arm].append((abs(pred[arm]-actual[arm]), actual[arm]))
        choice = min(arms, key=pred.get)  # committed order, independent of JSON object order
        decisive = pair["status"] in ("faster", "slower") and len(set(pred.values())) == 2
        projects[case["project"]] = dict(predicted_ns=pred, actual_ns=actual, choice=choice,
            status=pair["status"], correct=(choice == min(actual, key=actual.get)) if decisive else None,
            regret_ns=actual[choice]-min(actual.values()))
    decisions = [p["correct"] for p in projects.values() if p["correct"] is not None]
    summaries = {}
    for arm, pairs in errors.items():
        values = [err/t for err, t in pairs]
        summaries[arm] = dict(wape=sum(e for e, _ in pairs)/sum(t for _, t in pairs),
                              project_mape=mean(values), project_mape_interval=_interval(values))
    return dict(provenance="fixed-model holdout; typical file times, not sustained throughput",
                forecast_plan=evidence.digest(frozen), evaluation_rows=evidence.digest(observations),
                projects=len(projects), by_project=projects, arms=summaries, decided=len(decisions),
                correct=sum(decisions), ranking_accuracy=mean(decisions) if decisions else None,
                regret_ns=sum(p["regret_ns"] for p in projects.values()))
