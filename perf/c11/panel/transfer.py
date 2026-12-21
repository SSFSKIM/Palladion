"""Transfer two matched 1080p30 campaigns to the unfiltered chain-rule pair."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import mean

from .. import evidence, transfer30

ROOT = Path(__file__).with_name("chain")
TRAIN = ("recap", "physics")
PHASES = ("first", "edit")
MODELS = ("positions", "runs", "staged")
HOST = "palladion-l4-spot2"
TARGET = ("gears", "worked")
FROZEN = "9752c557c0e254640fabd5a22aaa14720dc484076b3c344ecb14feb1641d526c"


def scale(wall, encode, length, ratios):
    """File order: redraw original, redraw edit, cached original, cached edit."""
    runs, staged = [], []
    for elapsed, call, ratio in zip(wall, encode, ratios*2, strict=True):
        runs.append(elapsed*ratio)
        staged.append(elapsed-call + call*ratio)
    return dict(positions=[t*length for t in wall], runs=runs, staged=staged)


def _training():
    _, shots = transfer30._frozen(noto=True)
    for name in TRAIN:
        raw = (transfer30.ROOT/"noto"/(name+".json")).read_bytes()
        record = json.loads(raw)
        wall, encode = [], []
        for arm in ("redraw", "write-cache"):
            takes = [r for r in record["takes"] if r["arm"] == arm]
            for phase, key in zip(PHASES, ("first_ns", "wall_ns"), strict=True):
                wall.append(mean(t[key] for t in takes))
                encode.append(mean(t["file_stages"][phase]["calls_ns"]["encode"] for t in takes))
        yield dict(name=name, archive=hashlib.sha256(raw).hexdigest(), cpu=shots[name]["cpu"],
                   wall=wall, encode=encode)


def _predict(target, source):
    base = source["cpu"]
    return scale(source["wall"], source["encode"], target["first"]["positions"]/base["first"]["positions"],
                 [target[p]["runs"]/base[p]["runs"] for p in PHASES])


def forecast(shots):
    donors = list(_training())
    targets = {}
    for shot in shots:
        estimates = [_predict(shot["cpu"], d) for d in donors]
        targets[shot["name"]] = {m+"_ns": [mean(pair) for pair in zip(*(e[m] for e in estimates), strict=True)]
                                 for m in MODELS}
    return dict(host=HOST, source={d["name"]: d["archive"] for d in donors},
                inputs=evidence.digest(shots), target=targets)


def cross_check():
    """Retrospective: transfer each historical delivery to the other, not itself."""
    a, b = _training()
    result = {}
    for target, source in ((a, b), (b, a)):
        estimates = _predict(target["cpu"], source)
        wall = target["wall"]
        result[target["name"]] = {
            name: [sum(times[i:i+2])/sum(wall[i:i+2])-1 for i in (0, 2)]
            for name, times in estimates.items()
        }
    return result


def frozen():
    shots = json.loads((ROOT/"inputs.json").read_bytes())["shots"]
    raw = (ROOT/"forecast.json").read_bytes()
    evidence.require(hashlib.sha256(raw).hexdigest() == FROZEN, "forecast changed")
    forecasts = forecast(shots)
    evidence.require(tuple(s["name"] for s in shots) == TARGET and forecasts == json.loads(raw),
                     "different inputs or predictions")
    return forecasts, {s["name"]: s for s in shots}


def score(plan, rows):
    case, = plan["spec"]["cases"]
    name = case["workload"]
    evidence.require(plan["spec"]["host"] == HOST and name in TARGET, "outside chapter forecast")
    forecasts, shots = frozen()
    result = transfer30.price_shot(plan, rows, shots[name], forecasts["target"][name], models=MODELS)
    return dict(forecast_sha256=FROZEN, **result)


def campaign(left, right):
    """Report both workloads even if neither policy comparison was resolved."""
    results = [score(*sitting) for sitting in (left, right)]
    shots = {r["workload"]: r for r in results}
    evidence.require(set(shots) == set(TARGET), "need both chapter movies")
    rows = [row for _, takes in (left, right) for row in takes]
    for field in ("host", "driver", "device", "boot", "binary"):
        evidence.require(len({row[field] for row in rows}) == 1, f"different {field}")
    evidence.require(len({row[k] for row in rows for k in ("validated_run", "quiet_run")}) == 4,
                     "need separate validation and timing for each shot")
    a, b = TARGET
    shorter = [a if x < y else b if y < x else None for x, y in
               zip(shots[a]["both"]["observed_ns"], shots[b]["both"]["observed_ns"], strict=True)]
    errors = {m: mean(r["both"][m]["mean_absolute_error"] for r in results) for m in MODELS}
    return dict(shots=shots, shorter=shorter, mean_absolute_error=errors)


def _read(directory):
    plan = json.loads((directory/"plan.json").read_bytes())
    rows = list(map(json.loads, (directory/"observations.jsonl").read_bytes().splitlines()))
    return plan, rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sittings", type=Path, nargs="*", help="one or both revision-collect directories")
    directories = parser.parse_args().sittings
    if not directories:
        result = dict(retrospective=cross_check(), prospective=frozen()[0])
    elif len(directories) == 1:
        result = score(*_read(directories[0]))
    elif len(directories) == 2:
        result = campaign(*map(_read, directories))
    else:
        parser.error("expected zero, one or two sittings")
    print(json.dumps(result, indent=2))
