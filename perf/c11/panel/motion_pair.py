"""Compare visible movement at the same positions of a movie and its CPU port, not timing."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np

from .. import suite
from ..evidence import ANCHORS, require
from . import cadence, sample


def transition_pairs(reference, port, positions):
    counts = [[0]*3 for _ in range(3)]
    ink = dict(intersection=0, union=0, worst_position=None, worst_iou=None)
    missing, extra = [], []
    for i, a, b in zip(range(positions), reference, port, strict=True):
        require(a.shape == b.shape, "different video grids")
        # On dark backgrounds, measure overlap above 20% nominal video
        # range. Empty frames contribute no evidence in either direction.
        left, right = a >= 60, b >= 60
        overlap = int(np.count_nonzero(left & right))
        union = int(np.count_nonzero(left | right))
        ink["intersection"] += overlap
        ink["union"] += union
        if union and (ink["worst_iou"] is None or overlap/union < ink["worst_iou"]):
            ink.update(worst_position=i, worst_iou=overlap/union)
        if i:
            x = cadence._band(cadence._delta(a, old_a))
            y = cadence._band(cadence._delta(b, old_b))
            counts[x][y] += 1
            if x == 2 and y != 2:
                missing.append(i)
            if y == 2 and x != 2:
                extra.append(i)
        old_a, old_b = a, b
    return dict(reference_to_port=counts, only_reference_broad=missing, only_port_broad=extra, ink=ink)


def _planes(package, env):
    # Rasterize even held keys, quantizing only the final luma plane.
    with subprocess.Popen([suite.BIN/"pld-picture-pairs", package, "luma"],
                          stdout=subprocess.PIPE, env=env) as proc:
        while raw := proc.stdout.read(1920*1080):
            yield np.frombuffer(raw, np.uint8).reshape(1080, 1920)
        require(proc.wait() == 0, "CPU raster failed")


def reference(shot):
    """Alternate scores of the same timeline share one movie, not one script."""
    timeline = suite.NATIVE_CUTS.get(shot["name"], shot["name"])
    return json.loads((Path(__file__).parents[1]/"library"/timeline/"source.json").read_bytes())


def measure(movie, name):
    shot, = suite.catalog([name])["shots"]
    require(shot["split"] == "development", "development shots only")
    ref = reference(shot)
    hashes = ref["reference_sha256"] if "reference_sha256" in ref else ref["origin"]["sha256"]
    sha, = (v for k, v in hashes.items() if k.endswith("/"+ref["scene"]+".mp4"))
    with movie.open("rb") as stream:
        require(sha == hashlib.file_digest(stream, "sha256").hexdigest(), "different movie")
    require(ref["project"] == shot["project"] and ref["fps"] == shot["fps"] == 30
            and sample.probe(movie)[0] == ref["frames"] == shot["frames"], "different timeline")
    with suite.private_build(shot) as (root, script, env):
        info, _ = suite._build(shot, script, root/"first", env)
        require(not {"Surface", "Light"}.intersection(info["nodes"]), "need a 2D shot")
        result = transition_pairs(cadence._planes(movie, False), _planes(root/"first/scene.pldn", env),
                                  shot["frames"])
    return dict(name=name, input_sha256=shot["input_sha256"], movie_sha256=sha,
                package_hash=info["package_hash"], key_digest=info["key_digest"], **result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("movie", type=Path)
    timelines = {name for name, shot in suite.SHOTS.items() if shot[1] not in ANCHORS
                 and (Path(__file__).parents[1]/"library"/name/"source.json").is_file()}
    parser.add_argument("name", choices=sorted(timelines | {cut for cut, base in suite.NATIVE_CUTS.items()
                                                           if base in timelines}))
    args = parser.parse_args()
    print(json.dumps(measure(args.movie, args.name), indent=2))
