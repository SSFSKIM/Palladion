"""Exact-bit edit footprints on the CPU Tier 0 overlay. Not renderer timings."""
import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from . import evidence, parts, suite


def reduce(before, after, rows):
    changes, nonholds = [], []
    for i, (a, b, row) in enumerate(zip(before, after, rows, strict=True)):
        position, x, y, pixels, cells = row
        evidence.require((position, x, y) == (i, a, b), "unmatched timeline")
        if a == b:
            evidence.require(pixels is cells is None, "same-key positions must be excluded")
            continue
        evidence.require(type(cells) is type(pixels) is int and
                         0 <= cells <= 8100 and cells <= pixels <= 256*cells, "invalid edit footprint")
        changes.append([i, pixels, cells])
        if not i or b != after[i-1]:
            nonholds.append(changes[-1])

    def stats(items):
        return dict(positions=len(items), equal=sum(p == 0 for _, p, _ in items),
                    pixels=sum(p for _, p, _ in items), cells=sum(c for _, _, c in items))

    return dict(changed=stats(changes), nonholds=stats(nonholds), counts=changes)


def _pair(shot, zoom, root, script, env):
    _, a = suite._build(shot, script, root/"first", env)
    if zoom:
        old = "frame.animate(run_time=r).set(width=0.15)"
        new = old.replace("0.15", "0.1501")
        source = script.read_text()
        evidence.require(shot["name"] == "linearity" and source.count(old) == 1, "stale zoom edit")
        script.write_text(source.replace(old, new))
        edit_id = evidence.digest([shot["inputs"], old, new])
    else:
        suite.edit(shot, script)
        edit_id = shot["edit_sha256"]
    info, b = suite._build(shot, script, root/"edit", env)
    evidence.require(a != b, "edit changed no keys")
    return a, b, edit_id, info


def measure(shot, *, zoom=False):
    with suite.private_build(shot) as (root, script, env):
        a, b, _, _ = _pair(shot, zoom, root, script, env)
        raw = subprocess.check_output([suite.BIN/"pld-picture-pairs", root/"first/scene.pldn",
                                       "edits", root/"edit/scene.pldn"], env=env)
        return dict(name="zoom" if zoom else shot["name"], original_keys=evidence.digest(a),
                    edited_keys=evidence.digest(b), **reduce(a, b, map(json.loads, raw.splitlines())))


def export(destination, names):
    """Write verified CPU inputs in the consumer's paired-package format, without rendering."""
    panel = parts._shots()
    names = names or list(panel)
    evidence.require(len(set(names)) == len(names) and set(names) <= set(panel) | {"zoom"},
                     "expected distinct 2D development shots or zoom")
    archive = json.loads(gzip.decompress(Path(__file__).with_name("footprints.json.gz").read_bytes()))
    destination.mkdir(mode=0o700)
    original, edits = destination/"input", destination/"edits"
    original.mkdir()
    edits.mkdir()
    manifest = {}
    for label in names:
        zoom = label == "zoom"
        shot = panel["linearity" if zoom else label]
        with suite.private_build(shot) as (root, script, env):
            a, b, edit_id, info = _pair(shot, zoom, root, script, env)
            identity = dict(original_keys=evidence.digest(a), edited_keys=evidence.digest(b), edit_input=edit_id)
            for phase, path, key in [("first", original/(label+".pldn"), "original_sha256"),
                                     ("edit", edits/(label+"-edit.pldn"), "edited_sha256")]:
                shutil.copyfile(root/phase/"scene.pldn", path)
                identity[key] = hashlib.sha256(path.read_bytes()).hexdigest()
            metadata = dict(name=label, original_sha256=identity["original_sha256"], sha256=identity["edited_sha256"],
                            original_keys=identity["original_keys"], edit_sha256=edit_id, **info)
            (edits/(label+"-edit.json")).write_text(json.dumps(metadata)+"\n")
            (edits/(label+".keys.gz")).write_bytes(gzip.compress(json.dumps([a, b]).encode(), mtime=0))
            prior = archive["shots"].get(label, {})
            manifest[label] = dict(identity, matches_archive=all(prior.get(k) == v for k, v in identity.items()))
    (destination/"manifest.json").write_text(json.dumps(manifest, indent=2)+"\n")
    return manifest


def recorded():
    """Summarize the joined record. The second linearity edit isn't a new shot."""
    data = json.loads(gzip.decompress(Path(__file__).with_name("footprints.json.gz").read_bytes()))
    shots = {}
    for name, record in data["shots"].items():
        work = [r for r in record["counts"] if r[3] != "hold"]
        shots[name] = dict(nonholds=len(work), holds=len(record["counts"])-len(work),
                           excluded_description_changes=len(record["excluded"]),
                           equal=sum(r[1] == 0 for r in work), pixels=sum(r[1] for r in work),
                           cells=sum(r[2] for r in work), writes=sum(r[4] for r in work))
    zoom = shots.pop("zoom")
    totals = Counter()
    for row in shots.values():
        totals.update(row)
    return dict(totals=totals, shots=shots, zoom=zoom)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="measure named shots; omit to read the archived comparison")
    parser.add_argument("--export", type=Path, help="build packages and ordered CPU keys in a new directory")
    args = parser.parse_args()
    if args.export is not None:
        print(json.dumps(export(args.export, args.names), indent=2))
        raise SystemExit
    if not args.names:
        print(json.dumps(recorded(), indent=2))
        raise SystemExit
    panel = parts._shots()
    for name in args.names:
        if name != "zoom" and name not in panel:
            parser.error("expected a 2D development shot or zoom")
        print(json.dumps(measure(panel["linearity" if name == "zoom" else name], zoom=name == "zoom"),
                         separators=(",", ":")), flush=True)
