"""Replay a strictly collected cue revision from the compact per-take receipt."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import median

from . import evidence, revision

PIN = "1859df3dd4352262e2a2584be819ab500e131cea"
INPUT = "52c5358f9e7ddf2fc0a9e25f934daffc516b738f008db36fa96c77a98862a0a5"
require = evidence.require


def _takes(record):
    raw = Path(__file__).with_name("cue.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == INPUT, "cue inputs changed")
    shot = json.loads(raw)
    spec = revision._shot_spec("palladion-l4-spot2", shot, "master-1080p", verified=True)
    plan = evidence.make_plan(spec)
    require(record["commit"] == PIN and record["device"] == "vulkan NVIDIA L4"
            and record["case"] == spec["cases"][0] and record["plan_sha256"] == evidence.digest(plan),
            "not the booked cue comparison")
    for phase in ("first", "edit"):
        require(record["versions"][phase]["clip"]["package_hash"] == shot["cpu"][phase]["package_hash"],
                "wrong cue package")
    by_arm = {arm: [] for arm in spec["arms"]}
    for job, take in zip(plan["jobs"], record["takes"], strict=True):
        arm = job["arm"]
        require(take["index"] == job["index"] and take["arm"] == arm, "wrong take order")
        require(all(evidence._positive(take[k]) for k in ("first_ns", "wall_ns")), "invalid clock")
        work = take["revision_work"]
        require(work == dict(changed_positions=75, prior_keys=104, prior_cache_hits=104 if arm == "seed-read" else 0),
                "different revision or partial hits")
        for clip, policy in zip(take["files"], revision.POLICIES[arm], strict=True):
            sources = clip["sources"]
            require(clip["readbacks"] == (104 if policy == "write" else 0)
                    and sources.get("rendered", 0) == (0 if policy == "read" else 104)
                    and sources.get("cached", 0) == (104 if policy == "read" else 0)
                    and sources.get("reused", 0) == 227, "different cache work")
        by_arm[arm].append(take)
    return by_arm


def score(record):
    takes = _takes(record)

    def compare(control, candidate, *clocks):
        elapsed, mirrors = {}, {}
        for arm in (control, candidate):
            totals = [sum(t[k] for k in clocks) for t in takes[arm]]
            elapsed[arm] = sum(totals)
            mirrors[arm] = [(a+b)/2 for a, b in zip(totals[::2], totals[1::2], strict=True)]
        delta = [b-a for a, b in zip(mirrors[control], mirrors[candidate], strict=True)]
        winner = control if min(delta) > 0 else candidate if max(delta) < 0 else None
        return dict(delta_ns=delta, winner=winner, typical_ns={a: median(v) for a, v in mirrors.items()},
                    elapsed_ns=elapsed)

    both = compare("redraw", "seed-read", "first_ns", "wall_ns")
    regret = max(0, -median(both["delta_ns"])) if both["winner"] else None
    return dict(both=both, prediction="redraw", regret_ns=regret,
                write_first=compare("redraw", "seed-redraw", "first_ns"),
                read_edit=compare("seed-redraw", "seed-read", "wall_ns"),
                same_write=compare("seed-redraw", "seed-read", "first_ns"),
                redraw_after_write=compare("redraw", "seed-redraw", "wall_ns"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("receipt", type=Path)
    print(json.dumps(score(json.loads(parser.parse_args().receipt.read_bytes())), indent=2))
