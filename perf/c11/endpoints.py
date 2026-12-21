"""Reprice four collected L4 file trials. Not a new gate or isolation attestation."""
import gzip
import hashlib
import json
from pathlib import Path

from . import evidence, stages
from .evidence import require

ROOT = Path(__file__).parent
# Bind directories to the original plans, not today's SDK or scene sources.
PLANS = {
    "cube4k/1080": "32b5cd4a96ae9a36857bf3af81a23f2adbc9295799ae2d656e177d3e513ae3f5",
    "cube4k/2160": "9958d7a40c728347014c77837f8f2a4bb7946507bc035c478a71a1aa310baf53",
    "cue-run": "b63ce3823be207b5b9b655cceb63eb5ef1f7e778b8fc6d8e70cef4b1e779d106",
    "library/classroom/delivery": "607251d1473db3ce0819c676518a7604fae104bbc2e070b633d9f14e34ef55ee",
}
PHASES = ("first", "edit")


def _route(takes, n):
    samples = [(t["file_stages"][p], t[k]) for t in takes
               for p, k in zip(PHASES, ("first_ns", "wall_ns"), strict=True)]
    require(all(evidence._positive(ns) for _, ns in samples), "invalid file time")
    elapsed = sum(ns for _, ns in samples)
    encode = stages.summarize(samples)["nested_ns"]["encode"]
    require(0 < encode <= elapsed, "invalid encode time")
    positions = n * len(samples)
    return dict(takes=len(takes), positions=positions, file_ns=elapsed, encode_ns=encode,
                file_positions_per_s=positions*1e9/elapsed, encode_positions_per_s=positions*1e9/encode,
                rate_overstatement=elapsed/encode-1)


def summarize(record, compressed):
    case = record["case"]
    n = case["frames"]
    spec = dict(host="palladion-l4-spot2", mode="same-executable", cases=[case], arms=["redraw", "write-cache"])
    if case["workload"] == "unroll":
        spec.update(arms=["redraw", "seed-redraw", "seed-read"], extra_pairs=[["seed-redraw", "seed-read"]])
    plan = evidence.make_plan(spec)
    require(evidence.digest(plan) == record["plan_sha256"], "different experiment")
    require(hashlib.sha256(compressed).hexdigest() == record["frame_metrics_sha256"], "other frame series")
    frames = json.loads(gzip.decompress(compressed))
    clips, validation = {}, {}
    for phase in PHASES:
        clip = record["versions"][phase]["clip"]
        require(clip["committed"] == len(frames[phase]) == n and clip["drained"] is True, "incomplete clip")
        clips[phase] = clip["review_clip_sha256"]
        held = [f["quality"]["residual_delta_rms"] for f in frames[phase] if f["quality"]["source_held"]]
        validation[phase] = dict(holds=len(held), held_changes=sum(any(d) for d in held),
                                 peak_held_plane_rms=max((max(d) for d in held), default=None))
    probe = record["verification"]
    require(probe["file_sha256"] == clips["first"] and 0 < probe["file_ns"] <= probe["verified_ns"],
            "different verification probe")
    arms = {a: [] for a in spec["arms"]}
    for t, job in zip(record["takes"], plan["jobs"], strict=True):
        require(t["index"] == job["index"] and t["arm"] == job["arm"], "wrong take order")
        for file, phase in zip(t["files"], PHASES, strict=True):
            counts = file["sources"].values()
            require(file["review_clip_sha256"] == clips[phase] and sum(counts) == n
                    and all(type(x) is int and x >= 0 for x in counts), "different or incomplete file")
        arms[t["arm"]].append(t)
    return dict(routes={arm: _route(ts, n) for arm, ts in arms.items()}, validation=validation,
                probe={k: probe[k] for k in ("file_ns", "verified_ns")})


def replay():
    results = {}
    for name, digest in PLANS.items():
        folder = ROOT/name
        record = json.loads((folder/"receipt.json").read_bytes())
        require(record["plan_sha256"] == digest, "wrong recording")
        results[name] = summarize(record, (folder/"frames.json.gz").read_bytes())
    return results


if __name__ == "__main__":
    print(json.dumps(replay(), indent=2))
