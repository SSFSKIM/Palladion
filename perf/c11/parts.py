"""Closed lossless-part revision work from one-step CPU keys. No renderer or timing."""
import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path

from . import evidence, suite

require = evidence.require
ARCHIVE = Path(__file__).with_name("part-keys.json.gz")
PRODUCER_KEYS = Path(__file__).with_name("part-keys-ff98fed29.json.gz")


def replay(before, after, *, cut, slots, admissions=None, savings=None):
    require(len(before) == len(after) > 0 and evidence._positive(cut)
            and type(slots) is int and slots >= 0, "invalid replay")
    require(savings is None or (slots == 0 and admissions is not None), "savings need measured routes without history")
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
    if admissions is not None:
        require(set(admissions) == {i for i, v in enumerate(changed) if v}, "incomplete producer decisions")
        for i, (route, cells) in admissions.items():
            require(route in ("hold", "same", "local", "all_selected", "all_changed", "new_budget")
                    and type(cells) is int and (0 < cells <= 8100 if route == "local" else cells == 0)
                    and (route != "hold" or (i > 0 and after[i] == after[i-1])), "invalid producer decision")
    fresh = broken = local = zero = dirty_cells = 0
    dirty = piped = pipe_spans = holds = 0
    last = -2
    for start in range(0, n, cut):
        stop = min(start+cut, n)
        if not any(changed[start:stop]):
            if savings is not None:
                savings.append((stop-start, 0))
            continue
        saved = 0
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
            if changed[i] and admissions is not None:
                route, cells = admissions[i]
                if route == "local":
                    local += 1
                    dirty_cells += cells
                elif route == "same":
                    zero += 1
                else:
                    # A hold immediately following a skipped part has no staged predecessor.
                    broken += route == "hold"
                    fresh += 1
                    continue
            if savings is not None:
                saved += 8100 - (cells if changed[i] else 0)
            for mode, present in (("position", i < slots), ("distinct", before[i] in kept)):
                if present:
                    histories[mode]["changed" if changed[i] else "same"] += 1
                else:
                    missing.add(mode)
        if savings is not None:
            savings.append((stop-start, saved))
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
    work = {} if admissions is None else dict(fresh=fresh, broken_holds=broken, local=local, zero_patch=zero,
                                             readback_bytes=384*(8100*fresh+dirty_cells))
    return dict(positions=n, changed=sum(changed), changed_spans=_spans(changed), **work,
                parts=(n+cut-1)//cut, dirty_parts=dirty, pipe_spans=pipe_spans,
                piped=piped, unchanged_piped=piped-sum(changed), holds=holds, **histories)


def _spans(flags):
    return sum(v and (not i or not flags[i-1]) for i, v in enumerate(flags))


def bridge(history, *, max_gap):
    """Pay at most max_gap extra old pictures per eliminated decoder start."""
    gaps = [g for g in history["gaps"] if g <= max_gap]
    return dict(frames=history["decode"]+sum(gaps), spans=history["spans"]-len(gaps))


def _shots(names=None):
    catalog = suite.catalog(list(suite.SHOTS) if names is None else names)
    require(not catalog["gaps"], "incomplete library")
    return {s["name"]: s for s in catalog["shots"] if s["split"] == "development"
            and s["family"] in ("math", "illustration")}


def _recorded_panel():
    # The independent CPU inventory defines membership. Do not let a new
    # workload expand a historical comparison or an incomplete archive shrink it.
    record = json.loads((Path(__file__).parent/"screen30/noto/inputs.json").read_bytes())
    return {s["name"]: s for s in record["shots"] if s["split"] == "development"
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
    shots = _recorded_panel()
    require(shots.keys() == archive.keys(), "wrong panel")
    # The scripts that nine shots had then are gone (library/native-cuts.md), and camera_pixels was written anew when a
    # zoom came to go by equal ratios (the fifty-second landing). The others are still those recorded.
    gone = {*suite.NATIVE_CUTS.values(), "camera_pixels"}
    live = _shots([name for name in shots if name not in gone])
    require(all(shot["edit_sha256"] == shots[name]["edit_sha256"] for name, shot in live.items()), "stale keys")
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
    for name, shot in _shots(list(_recorded_panel())).items():
        with suite.private_build(shot) as (root, script, env):
            _, a = suite._build(shot, script, root/"first", env)
            suite.edit(shot, script)
            _, b = suite._build(shot, script, root/"edit", env)
            archive[name] = pack(a, b, shot)
    with destination.open("xb") as f:
        f.write(gzip.compress(json.dumps(archive, sort_keys=True, separators=(",", ":")).encode(), mtime=0))


PRODUCERS = {"c33f1adb8": "part-routes.json.gz", "f48b0849e": "part-routes-f48b0849e.json.gz"}


def producer_inputs(producer):
    """Return each recorded route with the exact key sequences it was measured on."""
    raw = gzip.decompress(PRODUCER_KEYS.read_bytes())
    keys = json.loads(raw)
    path = Path(__file__).with_name(PRODUCERS[producer])
    archive = json.loads(gzip.decompress(path.read_bytes()))
    require(archive["key_archive_sha256"] == hashlib.sha256(raw).hexdigest()
            and archive["shots"].keys() == keys.keys(), "producer used another panel")
    result = {}
    for name, rows in archive["shots"].items():
        decisions = {i: (route, cells) for i, route, cells in rows}
        require(len(decisions) == len(rows), "duplicate decision")
        result[name] = keys[name]["before"], keys[name]["after"], decisions
    return result


def study(*, height, cut, budget, conditioned=False):
    require(not conditioned or height == 1080, "producer decisions are 1080p only")
    producer = "c33f1adb8" if conditioned else None
    panel = producer_inputs(producer) if conditioned else {s: (a, b, None) for s, (a, b) in inputs().items()}
    w = height*16//9
    frame_bytes = w*height*3//2
    slots = budget//frame_bytes
    shots = {s: replay(a, b, cut=cut, slots=slots, admissions=decisions)
             for s, (a, b, decisions) in panel.items()}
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
                producer=producer, key_archive=(PRODUCER_KEYS if conditioned else ARCHIVE).name,
                slots=slots, shots=shots, totals=totals)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, help="write a new CPU archive and exit")
    parser.add_argument("--height", type=int, choices=(1080, 2160), default=1080)
    parser.add_argument("--mib", type=int, default=256)
    parser.add_argument("--cut", type=int, default=6)
    parser.add_argument("--conditioned", action="store_true", help="use the frozen 1080p producer decisions")
    args = parser.parse_args()
    if args.build:
        build(args.build)
    else:
        print(json.dumps(study(height=args.height, cut=args.cut, budget=args.mib << 20,
                               conditioned=args.conditioned), indent=2))
