"""Does an evenly spaced 12-cell sheet include evidence of a revision?

One CPU sample, 1080p composited RGB -> 480x270. Not GPU sheet bytes or latency.
"""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from . import parts, suite
from .evidence import require


def spread(n):
    # jobs.cpp spread(), nearest of k*(n-1)/11; no ties with this denominator.
    require(n >= 12, "need a full sheet")
    return [(k*(n-1) + 5)//11 for k in range(12)]


def repair(before, after):
    """Decoded full pictures, each version sampled at its own length. Not downscaled."""
    old, new = spread(len(before)), spread(len(after))
    prior = set(before)
    return dict(novel_positions=sum(k not in prior for k in after),
                novel_cells=sum(after[i] not in prior for i in new),
                different_cells=sum(before[i] != after[j] for i, j in zip(old, new, strict=True)))


def _choices(n, changed):
    require(changed and sorted(set(changed)) == changed
            and 0 <= changed[0] <= changed[-1] < n, "need changed positions on a full sheet")
    uniform = spread(n)
    targeted = uniform.copy()
    if not set(uniform).intersection(changed):
        mid = changed[(len(changed)-1)//2]
        nearest = min(range(1, 11), key=lambda i: abs(uniform[i]-mid))
        targeted[nearest] = mid
        targeted.sort()
    return dict(changed=changed, uniform=uniform, targeted=targeted)


def select(before, after):
    changed = [i for i, (a, b) in enumerate(zip(before, after, strict=True)) if a != b]
    return _choices(len(before), changed)


def _cell(rgb):
    # jobs.cpp downscale(), the 4x4 case. Average RGB codes, not linear light.
    h, w, _ = rgb.shape
    sums = rgb.reshape(h//4, 4, w//4, 4, 3).sum(axis=(1, 3), dtype=np.uint16)
    return ((sums + 8)//16).astype(np.uint8)


def compare(before, after):
    def diff(a, b):
        peak = np.abs(a.astype(np.int16) - b).max(axis=2)
        return [int(np.count_nonzero(peak)), int(peak.max()), int(np.count_nonzero(peak >= 16))]

    require(before.shape == after.shape and before.dtype == after.dtype == np.uint8, "different grids")
    return dict(frame=diff(before, after), cell=diff(_cell(before), _cell(after)))


def _pixels(package, i, root, env):
    # pld-tier0 composites over the actual display-list background.
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        work = Path(tmp)
        pdl = work/"frame.pdl"
        subprocess.run([suite.BIN/"pld-overlay-pdl", package, "--frame", str(i), "--size", "1920x1080",
                        "--out", pdl], env=env, check=True)
        subprocess.run([suite.BIN/"pld-tier0", "render", pdl, "--mode", "hybrid64", "--out",
                        work/"port", "--frames", "0", "--threads", "1"], env=env, check=True,
                       stdout=subprocess.DEVNULL)
        rgba = np.fromfile(work/"port_f0_s1.f32", dtype="<f4").reshape(1080, 1920, 4)
        rgb = rgba[:, :, :3].astype(np.float64)
        require(np.isfinite(rgb).all(), "nonfinite display value")
        return (np.clip(rgb, 0, 1)*255 + .5).astype(np.uint8)


def panel():
    return [name+"_native" if name+"_native" in suite.NATIVE_CUTS else name
            for name in parts._shots()]


def measure(name):
    require(name in panel(), "expected a development 2D timeline")
    shot, = suite.catalog([name])["shots"]
    with suite.private_build(shot) as (root, script, env):
        before, a = suite._build(shot, script, root/"before", env)
        suite.edit(shot, script)
        after, b = suite._build(shot, script, root/"after", env)
        choices = select(a, b)
        samples = {}
        for i in sorted(set(choices["uniform"] + choices["targeted"])):
            pair = [_pixels(root/side/"scene.pldn", i, root, env) for side in ("before", "after")]
            samples[str(i)] = compare(*pair)
    return dict(name=name, project=shot["project"], edit_sha256=shot["edit_sha256"],
                positions=len(a), before=before, after=after, changed=choices["changed"], samples=samples)


def score(row):
    choices = _choices(row["positions"], row["changed"])
    samples = row["samples"]
    require(set(samples) == {str(i) for i in choices["uniform"]+choices["targeted"]}, "incomplete samples")
    changed = set(row["changed"])
    report = {}
    for policy in ("uniform", "targeted"):
        positions = choices[policy]
        data = [samples[str(i)] for i in positions]
        report[policy] = dict(key=sum(i in changed for i in positions),
                              frame=sum(s["frame"][0] > 0 for s in data),
                              cell=sum(s["cell"][0] > 0 for s in data),
                              strong=sum(s["cell"][2] > 0 for s in data),
                              peak=max(s["cell"][1] for s in data))
    return report


RECORD = "7340ad4fc9bde7144370516fd922122ab1ecbbd5ad1b78805ce06df64b6aad8a"


def recorded():
    path = Path(__file__).with_name("sheet-audit.json.gz")
    raw = gzip.decompress(path.read_bytes())
    require(hashlib.sha256(raw).hexdigest() == RECORD, "not the recorded panel")
    return json.loads(raw)


if __name__ == "__main__":
    from .panel import ripple

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, help="write a fresh panel instead of reading the archive")
    args = parser.parse_args()
    if args.build:
        rows = [measure(name) for name in panel()]
        with args.build.open("xb") as f:
            f.write(gzip.compress(json.dumps(rows, separators=(",", ":")).encode(), mtime=0))
    else:
        rows = recorded()
    for r in rows:
        print(json.dumps(dict(name=r["name"], **score(r))))
    for r in ripple.load():
        print(json.dumps(dict(project=r["project"], **repair(r["before"], r["final"]))))
