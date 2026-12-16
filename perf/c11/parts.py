"""Closed lossless-part revision work from one-step CPU keys. No renderer or timing."""
import argparse
from collections import Counter
import gzip
import json
from pathlib import Path

from . import evidence, suite

require = evidence.require
ARCHIVE = Path(__file__).with_name("part-keys.json.gz")


def replay(before, after, *, cut, slots):
    require(len(before) == len(after) > 0 and evidence._positive(cut)
            and type(slots) is int and slots >= 0, "invalid replay")
    # Two append-only controls. No prior knowledge of which positions will change.
    kept = set()
    for key in before:
        if len(kept) == slots:
            break
        kept.add(key)
    histories = {k: dict(same=0, changed=0, decode=0, spans=0, gaps=[]) for k in ("position", "distinct")}
    previous = {}
    n = len(before)
    changed = [a != b for a, b in zip(before, after, strict=True)]
    dirty = piped = pipe_spans = holds = 0
    last = -2
    for start in range(0, n, cut):
        stop = min(start+cut, n)
        if not any(changed[start:stop]):
            continue
        dirty += 1
        piped += stop-start
        pipe_spans += start != last+1
        missing = set()
        for i in range(start, stop):
            held = i == last+1 and after[i] == after[last]
            last = i
            if held:
                holds += 1
                continue
            for mode, present in (("position", i < slots), ("distinct", before[i] in kept)):
                if present:
                    histories[mode]["changed" if changed[i] else "same"] += 1
                else:
                    missing.add(mode)
        # A missing old source forces a complete old-part decode for this policy,
        # even if every other position is retained. Not a bound on partial seek.
        for mode in missing:
            h = histories[mode]
            h["decode"] += stop-start
            if previous.get(mode) != start:
                h["spans"] += 1
                if mode in previous:
                    h["gaps"].append(start-previous[mode])
            previous[mode] = stop
    return dict(positions=n, changed=sum(changed), changed_spans=_spans(changed),
                parts=(n+cut-1)//cut, dirty_parts=dirty, pipe_spans=pipe_spans,
                piped=piped, unchanged_piped=piped-sum(changed), holds=holds, **histories)


def _spans(flags):
    return sum(v and (not i or not flags[i-1]) for i, v in enumerate(flags))


def bridge(history, *, max_gap):
    """Pay at most max_gap extra old pictures per eliminated decoder start."""
    gaps = [g for g in history["gaps"] if g <= max_gap]
    return dict(frames=history["decode"]+sum(gaps), spans=history["spans"]-len(gaps))


def _shots():
    catalog = suite.catalog(list(suite.SHOTS))
    require(not catalog["gaps"], "incomplete library")
    return {s["name"]: s for s in catalog["shots"] if s["split"] == "development"
            and s["family"] in ("math", "illustration")}


def pack(a, b, shot):
    # Equality within a shot is sufficient. Retain both raw stream digests.
    labels = {}
    def encode(keys):
        return [labels.setdefault(k, len(labels)) for k in keys]
    return dict(input_sha256=shot["edit_sha256"], original_keys=evidence.digest(a),
                edited_keys=evidence.digest(b), before=encode(a), after=encode(b))


def inputs():
    archive = json.loads(gzip.decompress(ARCHIVE.read_bytes()))
    shots = _shots()
    require(shots.keys() == archive.keys(), "wrong panel")
    result = {}
    for name, record in archive.items():
        shot = shots[name]
        a, b = record["before"], record["after"]
        require(record["input_sha256"] == shot["edit_sha256"]
                and len(a) == len(b) == shot["frames"] and a != b, "stale keys")
        result[name] = a, b
    return result


def build(destination):
    archive = {}
    for name, shot in _shots().items():
        with suite.private_build(shot) as (root, script, env):
            _, a = suite._build(shot, script, root/"first", env)
            suite.edit(shot, script)
            _, b = suite._build(shot, script, root/"edit", env)
            archive[name] = pack(a, b, shot)
    with destination.open("xb") as f:
        f.write(gzip.compress(json.dumps(archive, sort_keys=True, separators=(",", ":")).encode(), mtime=0))


def study(*, height, cut, budget):
    w = height*16//9
    frame_bytes = w*height*3//2
    slots = budget//frame_bytes
    shots = {s: replay(a, b, cut=cut, slots=slots) for s, (a, b) in inputs().items()}
    totals = Counter()
    for row in shots.values():
        for key, value in row.items():
            if isinstance(value, dict):
                for kind, number in value.items():
                    if kind != "gaps":
                        totals[key+"_"+kind] += number
            else:
                totals[key] += value
    return dict(height=height, frame_bytes=frame_bytes, cut=cut, budget_per_shot=budget,
                slots=slots, shots=shots, totals=totals)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, help="write a new CPU archive and exit")
    parser.add_argument("--height", type=int, choices=(1080, 2160), default=1080)
    parser.add_argument("--mib", type=int, default=256)
    parser.add_argument("--cut", type=int, default=6)
    args = parser.parse_args()
    if args.build:
        build(args.build)
    else:
        print(json.dumps(study(height=args.height, cut=args.cut, budget=args.mib << 20), indent=2))
