"""Score one accepted sitting against the preregistered 30 Hz development screen."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import mean

from . import evidence, revision, screen

require = evidence.require
FROZEN = "ec5c0d69eb615b03045621a894c2f5cb542768432dd2e32c2c61e6eb712f4d8e"


def _frozen():
    """Reconstruct the estimates from the actual CPU inputs, before reading observations."""
    directory = Path(__file__).with_name("screen30")
    raw = (directory/"forecast.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == FROZEN, "forecast changed")
    forecast = json.loads(raw)
    raw = (directory/"inputs.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == forecast["inputs_sha256"], "inputs changed")
    source = forecast["source"]
    baseline = source["vertex_form"]
    targets = {}
    shots = {}
    for shot in json.loads(raw)["shots"]:
        name = shot["name"]
        cpu, n = shot["cpu"], shot["frames"]
        shots[name] = shot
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
        targets[name] = item
    require(targets == forecast["target"], "forecast does not reproduce")
    return targets, shots


def panel():
    return _frozen()[0]


def _price(observation, predictions, phase):
    observed = [observation[k+"_ns"] for k in ("control", "candidate")]
    arms = ["redraw", "write-cache"]
    winner = {"faster": arms[1], "slower": arms[0], "indistinguishable": None}[observation["status"]]
    result = dict(observed_ns=observed, winner=winner, difference_range_ns=observation["difference_range_ns"])
    for model in ("baseline", "alternate"):
        if model+"_ns" not in predictions:
            continue
        times = predictions[model+"_ns"]
        costs = [sum(times[:2]), sum(times[2:])] if phase is None else times[phase::2]
        chosen = costs.index(min(costs))
        errors = [(p-a)/a for p, a in zip(costs, observed, strict=True)]
        result[model] = dict(predicted_ns=costs, signed_error=errors, mean_absolute_error=mean(map(abs, errors)),
                             choice=arms[chosen], regret_ns=observed[chosen]-min(observed) if winner else None)
    return result


def score(plan, rows):
    case, = plan["spec"]["cases"]
    name = case["workload"]
    targets, shots = _frozen()
    require(name in shots, "shot outside forecast")
    # Replay must survive SDK and fixture changes on main. The runner still
    # requires its live input; only this reader uses the pinned CPU catalog.
    expected = revision._shot_spec(plan["spec"]["host"], shots[name], "master-1080p", verified=True, height=1080)
    require(evidence.digest(plan) == evidence.digest(evidence.make_plan(expected)), "plan differs from forecast")
    packages = [shots[name]["cpu"][phase]["package_hash"] for phase in ("first", "edit")]
    point = screen._size_point((plan, rows), 1080)
    require(point["identity"]["packages"] == packages, "different built package from forecast")
    require(point["identity"]["device"] == "vulkan NVIDIA L4", "expected NVIDIA L4")
    for row in rows:
        require(tuple(map(revision._policy, row["files"])) == revision.POLICIES[row["arm"]],
                "file counters do not match cache policy")
    pair, = evidence.judge(plan, rows)["comparisons"]
    return dict(workload=name, forecast_sha256=FROZEN, observations_sha256=point["observations_sha256"],
                original=_price(pair["first_file"], targets[name], 0),
                edit=_price(pair, targets[name], 1), both=_price(pair["two_files"], targets[name], None))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sitting", type=Path, nargs="?", help="output of revision-collect; omit to replay forecasts")
    d = parser.parse_args().sitting
    result = panel() if d is None else score(json.loads((d/"plan.json").read_text()),
                                             list(map(json.loads, (d/"observations.jsonl").read_text().splitlines())))
    print(json.dumps(result, indent=2))
