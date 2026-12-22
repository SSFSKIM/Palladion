"""Score one accepted sitting against the preregistered 30 Hz development screen."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import mean

from . import evidence, revision, screen

require = evidence.require
FROZEN = "ec5c0d69eb615b03045621a894c2f5cb542768432dd2e32c2c61e6eb712f4d8e"
NOTO = "c1aa9deac0c4b85cebe0c3e3fb09819a219ef2b8d2f3712f0553859e0933316b"
ROOT = Path(__file__).with_name("screen30")


def _frozen(*, noto=False):
    """Reconstruct the estimates from the actual CPU inputs, before reading observations."""
    directory = ROOT/"noto" if noto else ROOT
    raw = (directory/"forecast.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == (NOTO if noto else FROZEN), "forecast changed")
    forecast = json.loads(raw)
    raw = (directory/"inputs.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == forecast["inputs_sha256"], "inputs changed")
    shots = {s["name"]: s for s in json.loads(raw)["shots"]}
    if noto:
        # The new catalog inventories every port. Only these repeats were booked.
        shots = {name: shots[name] for name in ("recap", "physics")}
    targets = _predict(forecast["source"], shots, noto=noto)
    require(targets == forecast["target"], "forecast does not reproduce")
    return targets, shots


def _predict(source, shots, *, noto):
    baseline = source["vertex_form"]
    targets = {}
    for name, shot in shots.items():
        cpu, n = shot["cpu"], shot["frames"]
        edit = cpu["revision"]
        item = dict(frames=n, revision=edit, input_sha256=shot["edit_sha256"],
                    baseline_ns=[v*n/baseline["frames"] for v in baseline["ns"]])
        if shot["family"] in ("math", "illustration"):
            exemplar = source["vertex_form" if shot["family"] == "math" else "illustration"]
            first, second, write, revise = exemplar["ns"]
            fresh = write/exemplar["distinct"]
            hit = (revise-exemplar["new"]*fresh)/exemplar["hits"]
            item["alternate_ns"] = [first*cpu["first"]["runs"]/exemplar["runs"],
                                    second*cpu["edit"]["runs"]/exemplar["runs"],
                                    fresh*cpu["first"]["distinct"],
                                    fresh*edit["new_distinct"]+hit*edit["shared_distinct"]]
        if noto:
            previous = json.loads((ROOT/f"{name}.json").read_bytes())["score"]
            item["previous_observations_sha256"] = previous["observations_sha256"]
            item["previous_ns"] = [previous[phase]["observed_ns"][arm]
                                   for arm in (0, 1) for phase in ("original", "edit")]
        targets[name] = item
    return targets


def panel(*, noto=False):
    return _frozen(noto=noto)[0]


def _price(observation, predictions, phase, *, models=("baseline", "alternate", "previous")):
    observed = [observation[k+"_ns"] for k in ("control", "candidate")]
    arms = ["redraw", "write-cache"]
    winner = {"faster": arms[1], "slower": arms[0], "indistinguishable": None}[observation["status"]]
    result = dict(observed_ns=observed, winner=winner, difference_range_ns=observation["difference_range_ns"])
    for model in models:
        if model+"_ns" not in predictions:
            continue
        times = predictions[model+"_ns"]
        costs = [sum(times[:2]), sum(times[2:])] if phase is None else times[phase::2]
        chosen = costs.index(min(costs))
        errors = [(p-a)/a for p, a in zip(costs, observed, strict=True)]
        result[model] = dict(predicted_ns=costs, signed_error=errors, mean_absolute_error=mean(map(abs, errors)),
                             choice=arms[chosen], regret_ns=observed[chosen]-min(observed) if winner else None)
    return result


def score(plan, rows, *, noto=False):
    case, = plan["spec"]["cases"]
    name = case["workload"]
    targets, shots = _frozen(noto=noto)
    require(name in shots, "shot outside forecast")
    result = price_shot(plan, rows, shots[name], targets[name], models=("baseline", "alternate", "previous"))
    return dict(forecast_sha256=NOTO if noto else FROZEN, **result)


def price_shot(plan, rows, shot, predictions, *, models):
    # Replay must survive SDK and fixture changes on main. The runner still
    # requires its live input; only this reader uses the pinned CPU catalog.
    expected = revision._shot_spec(plan["spec"]["host"], shot, "master-1080p", verified=True, height=1080)
    require(evidence.digest(plan) == evidence.digest(evidence.make_plan(expected)), "plan differs from forecast")
    packages = [shot["cpu"][phase]["package_hash"] for phase in ("first", "edit")]
    point = screen._size_point((plan, rows), 1080)
    require(point["identity"]["packages"] == packages, "different built package from forecast")
    require(point["identity"]["device"] == "vulkan NVIDIA L4", "expected NVIDIA L4")
    for row in rows:
        require(all(f["device"] == point["identity"]["device"] for f in row["files"]), "clip device mismatch")
        require(tuple(map(revision._policy, row["files"])) == revision.POLICIES[row["arm"]],
                "file counters do not match cache policy")
    pair, = evidence.judge(plan, rows)["comparisons"]
    return dict(workload=shot["name"],
                observations_sha256=point["observations_sha256"],
                original=_price(pair["first_file"], predictions, 0, models=models),
                edit=_price(pair, predictions, 1, models=models),
                both=_price(pair["two_files"], predictions, None, models=models))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sitting", type=Path, nargs="?", help="output of revision-collect; omit to replay forecasts")
    parser.add_argument("--noto", action="store_true", help="score the separate Noto Serif repeat")
    args = parser.parse_args()
    d = args.sitting
    if d is None:
        result = panel(noto=args.noto)
    else:
        rows = list(map(json.loads, (d/"observations.jsonl").read_text().splitlines()))
        result = score(json.loads((d/"plan.json").read_text()), rows, noto=args.noto)
    print(json.dumps(result, indent=2))
