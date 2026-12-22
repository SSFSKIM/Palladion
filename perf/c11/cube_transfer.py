"""A prospective 1080p to 4K transfer check, not a new independent production."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import mean

from . import evidence, revision, screen, transfer30

ROOT = Path(__file__).with_name("cube4k")
HOST = "palladion-l4-spot2"
# Both descend from 1799197bf and change only the two ci/jobs.d/c11.toml
# job arguments. The daemon hash alone doesn't identify the timed Python.
PINS = {1080: "5d8204039d5c2f891776150791e2e47f5814fea2",
        2160: "6310e9b0a35c83ce90124256388a4939bfa996bd"}
FROZEN = "bd83ea1a5667e2867a8cf86d8b7b020665dc4f6d6a4d1643a5cec26aba7fce82"
MODELS = ("flat", "area", "illustration")
ARMS = ("redraw", "write-cache")
require = evidence.require


def _times(takes):
    return [mean(r[key] for r in takes if r["arm"] == arm)
            for arm in ARMS for key in ("first_ns", "wall_ns")]


def _predict(base, ratios):
    return dict(flat_ns=base, area_ns=[4*t for t in base],
                illustration_ns=[t*r for t, r in zip(base, ratios, strict=True)])


def _rebuild():
    """Only prior measurements and the CPU census are visible to this step."""
    sources = {}

    def source(path):
        raw = (ROOT.parent/path).read_bytes()
        sources[path] = hashlib.sha256(raw).hexdigest()
        return json.loads(raw)

    old = source("screen30/cube_shell.json")
    archive = source("illustration-delivery.json")
    catalog = source("cube4k/inputs.json")
    shot, = catalog["shots"]
    require(not catalog["gaps"] and shot["name"] == "cube_shell"
            and shot["edit_sha256"] == old["case"]["input_sha256"], "different input")
    times = {s["extent"][1]: _times(s["takes"]) for s in archive["series"]}
    ratios = [hi/lo for hi, lo in zip(times[2160], times[1080], strict=True)]
    return dict(sources=sources, host=HOST, order=["redraw.first", "redraw.edit", "write-cache.first",
                                                 "write-cache.edit"],
                primary="original plus one edit through file close at 3840x2160; equal policy weight",
                matched="apply the same factors to the new 1080p reference separately",
                illustration_ratios=ratios, predictions=_predict(_times(old["takes"]), ratios)), shot


def _frozen():
    raw = (ROOT/"forecast.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == FROZEN, "forecast changed")
    rebuilt, shot = _rebuild()
    require(rebuilt == json.loads(raw), "forecast inputs changed")
    return rebuilt, shot


def forecast():
    return _frozen()[0]


def _point(records, height, shot):
    plan, rows = records
    spec = revision._shot_spec(HOST, shot, "master-1080p", verified=True, height=height)
    require(evidence.digest(plan) == evidence.digest(evidence.make_plan(spec)), "plan differs from forecast")
    point = screen._size_point(records, height)
    require(point["commit"] == PINS[height], "different runner from the booked pin")
    identity = point["identity"]
    require(identity["packages"] == [shot["cpu"][k]["package_hash"] for k in ("first", "edit")],
            "different package from CPU census")
    require(identity["device"] == "vulkan NVIDIA L4", "expected NVIDIA L4")
    for row in rows:
        require(tuple(map(revision._policy, row["files"])) == revision.POLICIES[row["arm"]],
                "file counters do not match cache policy")
        require(all(f["device"] == identity["device"] for f in row["files"]), "clip device mismatch")
    return point


def score(mid, high):
    frozen, shot = _frozen()
    a = _point(mid, 1080, shot)
    b = _point(high, 2160, shot)
    screen._matched(a, b)
    # revision.run stamps time_ns on the measured host; judge requires one
    # value across each sitting. Argument order alone doesn't prove run order.
    require(0 < int(mid[1][0]["sitting"]) < int(high[1][0]["sitting"]), "1080p must precede 4K")
    measured, = evidence.judge(*high)["comparisons"]

    def prices(predictions):
        return {name: transfer30._price(obs, predictions, phase, models=MODELS)
                for name, obs, phase in (("original", measured["first_file"], 0), ("edit", measured, 1),
                                         ("both", measured["two_files"], None))}

    return dict(forecast_sha256=FROZEN, observations_sha256=[a["observations_sha256"], b["observations_sha256"]],
                historical=prices(frozen["predictions"]),
                matched=prices(_predict(_times(mid[1]), frozen["illustration_ratios"])))


def _read(root):
    return (json.loads((root/"plan.json").read_bytes()),
            list(map(json.loads, (root/"observations.jsonl").read_text().splitlines())))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("collections", type=Path, nargs="*", help="accepted 1080p then 2160p, or neither")
    paths = parser.parse_args().collections
    if len(paths) not in (0, 2):
        parser.error("supply both extents or neither")
    print(json.dumps(score(*map(_read, paths)) if paths else forecast(), indent=2))
