"""Versioned silent native development sequences; CPU evaluation, never delivery timing."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import subprocess

from . import evidence, suite

require = evidence.require
# Original and revised solved lengths at 30 Hz, then the revised build arguments.
# Keep separate from SHOTS: changing a duration is part of these revisions.
EDITS = {
    "live_tangent": (207, 177, "duration=3, coefficient=.55, follow=.14, capture_at=2"),
    "line_pencil": (240, 180, "through=(3, 5), seconds=1.5"),
    "like_terms": (269, 256, "repeat='A', stable='B', sweep=1.2"),
    "ranked_dice": (274, 298, "dice=(2, 4, 3)"),
    "matrix_slot": (220, 220, "edits=('14', '72', '9'), shift=.33"),
    "birthday": (288, 288, "sizes=(5, 20, 25, 50)"),
}
ARCHIVE = Path(__file__).with_name("native-v1.json.gz")
FROZEN = "f6b5c6ed2cbee4eea475c5de70885572a02431d20017e1b9eb45e7071aea22f6"


def join(keys, rows):
    pictures = []
    for i, (expected, (position, key, picture)) in enumerate(zip(keys, rows, strict=True)):
        require(position == i and key == expected and re.fullmatch(evidence.SHA, picture),
                "wrong overlay position, key or digest")
        pictures.append(picture)
    return pictures


def pictures(package, env, keys):
    data = subprocess.check_output([suite.BIN/"pld-picture-pairs", package, "overlay-digests"], env=env)
    return join(keys, map(json.loads, data.splitlines()))


def _ranges(mask):
    ranges = []
    for i, marked in enumerate(mask):
        if not marked:
            continue
        if ranges and ranges[-1][1] == i:
            ranges[-1][1] += 1
        else:
            ranges.append([i, i+1])
    return ranges


def _difference(a, b):
    ranges = _ranges(old != new for old, new in zip(a, b))
    novel = set(b) - set(a)
    return dict(changed_ranges=ranges, changed=sum(end-start for start, end in ranges),
                novel_positions=sum(k in novel for k in b), novel_distinct=len(novel))


def contrast(before, after):
    """Compare the overlap by position, and the entire revision by content."""
    seen = {}
    for version in (before, after):
        for key, picture in zip(version["keys"], version["pictures"], strict=True):
            require(seen.setdefault(key, picture) == picture, "same key with different overlay")
    a, b = len(before["keys"]), len(after["keys"])
    keys = _difference(before["keys"], after["keys"])
    images = _difference(before["pictures"], after["pictures"])
    old_keys, old_images = set(before["keys"]), set(before["pictures"])
    returning = _ranges(k not in old_keys and p in old_images
                        for k, p in zip(after["keys"], after["pictures"], strict=True))
    return dict(overlap=min(a, b), removed_tail=max(0, a-b), added_tail=max(0, b-a),
                novel_key_old_overlay=returning,
                keys=keys, pictures=images, key_only=keys["changed"]-images["changed"])


def _timeline(package):
    from palladion.ir import container, schema_fb as fb
    pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir, 0)
    comp, baked = pkg.Composition(), pkg.Baked()
    timing = comp.Timing()
    require(timing.IntervalsLength() == baked.SolvedLength(), "incomplete solve")
    intervals = []
    for i in range(baked.SolvedLength()):
        span = baked.Solved(i)
        label = timing.Intervals(i).Label()
        intervals.append([span.Start(), span.End(), label.decode() if label else None])
    cues = [[comp.Cues(i).Name().decode(), comp.Cues(i).Time()] for i in range(comp.CuesLength())]
    return dict(root=timing.Root(), intervals=intervals, cues=cues)


def _variants(name):
    original, revised, args = EDITS[name]
    cases = dict(original=(original, ""), edit=(revised, args))
    if name == "like_terms":
        cases["proportion"] = (revised, args + ", metric='proportion'")
    return cases


def measure(name):
    path = suite.ROOT/"examples"/name/"scene.py"
    inputs = {str(p.relative_to(suite.ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in suite._inputs(path)}
    shot = dict(script=str(path.relative_to(suite.ROOT)), inputs=inputs, fps=30)
    versions = {}
    with suite.private_build(shot) as (root, script, env):
        source = script.read_text()
        require(source.count(".run(build())") == 1, "changed native entry point")
        for label, (length, arguments) in _variants(name).items():
            if arguments:
                script.write_text(source.replace(".run(build())", f".run(build({arguments}))"))
            out = root/label
            info, keys = suite._build(dict(shot, frames=length), script, out, env)
            package = out/"scene.pldn"
            timeline = _timeline(package)
            require(timeline["intervals"][timeline["root"]][:2] == [0, length], "wrong root interval")
            staged = dict(inputs)
            staged[shot["script"]] = hashlib.sha256(script.read_bytes()).hexdigest()
            versions[label] = dict(arguments=arguments, input_sha256=evidence.digest(staged),
                                   timeline=timeline, keys=keys, pictures=pictures(package, env, keys), **info)
    return dict(**shot, versions=versions)


def summarize(panel):
    require(panel["format"] == "c11.native/1" and panel["extent"] == [1920, 1080]
            and panel["steps"] == 1 and set(panel["shots"]) == set(EDITS), "wrong native panel")
    result = {}
    for name, shot in panel["shots"].items():
        versions = shot["versions"]
        expected = _variants(name)
        require(shot["fps"] == 30 and versions.keys() == expected.keys(), "wrong versions")
        for label, (length, arguments) in expected.items():
            v = versions[label]
            require(v["arguments"] == arguments and v["positions"] == len(v["keys"]) == length
                    and v["key_digest"] == evidence.digest(v["keys"]), "different revision or timeline")
        result[name] = contrast(versions["original"], versions["edit"])
        if name == "like_terms":
            result["like_terms_metric"] = contrast(versions["edit"], versions["proportion"])
    return result


def frozen():
    raw = gzip.decompress(ARCHIVE.read_bytes())
    require(hashlib.sha256(raw).hexdigest() == FROZEN, "native recording changed")
    return json.loads(raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, help="record all versions in a new gzip, otherwise replay v1")
    args = parser.parse_args()
    if args.build:
        panel = dict(format="c11.native/1", extent=[1920, 1080], steps=1,
                     pictures="BLAKE3 of CPU Tier 0 transparent RGBA float bytes; no background or IDs",
                     shots={name: measure(name) for name in EDITS})
    else:
        panel = frozen()
    summary = summarize(panel)
    if args.build:
        with args.build.open("xb") as f:
            f.write(gzip.compress(json.dumps(panel, separators=(",", ":")).encode(), mtime=0))
    print(json.dumps(summary, indent=2))
