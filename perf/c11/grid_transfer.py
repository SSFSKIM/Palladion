"""Predict CPU raster quality rankings at native size; no time, GPU or encode inference."""
import argparse
from collections import Counter
import hashlib
import itertools
import json
from pathlib import Path
import subprocess
import tempfile

from . import parts, render_quality as rq, suite
from .evidence import require

HEIGHTS = (180, 1080, 2160)
PAIRS = tuple(itertools.combinations(HEIGHTS, 2))
METRICS = ("mse_code2", "max_abs_code", "over8", "mean_de", "max_de")


def positions(name, frames):
    require(frames >= 3, "not three thirds")
    def rank(i):
        return hashlib.sha256(f"c11-grid-v1/{name}/{i}".encode()).digest()
    return [min(range(t*frames//3, (t+1)*frames//3), key=rank) for t in range(3)]


def regret(proxy, target):
    require(proxy and proxy.keys() == target.keys(), "different options")
    winners = [m for m in proxy if proxy[m] == min(proxy.values())]
    if len(winners) != 1:
        return dict(status="undecided", extra=None)
    extra = target[winners[0]]-min(target.values())
    tied = sum(v == min(target.values()) for v in target.values()) > 1
    return dict(status="wrong" if extra else "tied" if tied else "right", extra=extra)


def compare(grid):
    require(set(grid) == set(HEIGHTS), "missing extent")
    if any(v is None for v in grid.values()):
        return None
    return [regret(grid[a], grid[b]) for a, b in PAIRS]


def draw():
    return [dict(name=s["name"], project=s["project"], family=s["family"], frames=s["frames"],
                 input_sha256=s["input_sha256"], positions=positions(s["name"], s["frames"]))
            for s in parts._shots().values()]


def point(package, frame, h, tmp, env):
    w = h*16//9
    size = f"{w}x{h}"
    pdl = tmp/"frame.pdl"
    proc = subprocess.run([suite.BIN/"pld-overlay-pdl", package, "--frame", str(frame),
                           "--size", size, "--out", pdl], env=env, capture_output=True, text=True)
    if proc.returncode == 1 and "PDL v1 stores codes" in proc.stderr:
        return dict(height=h, refused="fractional_paint")
    proc.check_returncode()
    subprocess.run([suite.BIN/"pld-exact", pdl, "--out", tmp/"exact", "--frames", "0", "--threads", "1"],
                   check=True, stdout=subprocess.DEVNULL, env=env)
    ref = tmp/"exact_f0_s1.f32"
    modes = {}
    for mode in rq.MODES:
        result = json.loads(subprocess.check_output([suite.BIN/"pld-tier0", "render", pdl, "--mode", mode,
                            "--out", tmp/mode, "--frames", "0", "--threads", "1"], env=env))
        require(result["mode"] == mode and result["size"] == [w,h] and result["frame"] == 0
                and result["scale"] == 1 and result["wide_w"] == 64 and result["threads"] == 1,
                "wrong raster settings")
        image = tmp/f"{mode}_f0_s1.f32"
        q = json.loads(subprocess.check_output([suite.BIN/"pld-compare", "image", ref, image, "--size", size], env=env))
        require(q["size"] == [w,h] and q["channels"] == 4, "wrong comparison grid")
        modes[mode] = dict(sha256=rq._sha(image), mse_code2=q["mse_code2"], max_abs_code=q["max_abs_code"],
                           over8=q["pixels_over"]["8"], mean_de=q["delta_e2000"]["mean"],
                           max_de=q["delta_e2000"]["max"], worst_pixel=q["worst_pixel"],
                           overflows=result["overflows"], gap_violations=result["gap_violations"])
        image.unlink()
    return dict(height=h, pdl_sha256=rq._sha(pdl), reference_sha256=rq._sha(ref), modes=modes)


def measure(item):
    shot, = suite.catalog([item["name"]])["shots"]
    require(item["input_sha256"] == shot["input_sha256"], "changed input")
    tools = {p.name: rq._sha(p) for p in rq.TOOLS}
    with suite.private_build(shot) as (root, script, env):
        first, keys = suite._build(shot, script, root/"first", env)
        require(not {"Surface", "Light"}.intersection(first["nodes"]), "need pure overlay")
        samples = []
        for index in item["positions"]:
            grids = []
            for h in HEIGHTS:
                with tempfile.TemporaryDirectory(dir=root) as tmp:
                    grids.append(point(root/"first/scene.pldn", index, h, Path(tmp), env))
            samples.append(dict(position=index, key=keys[index], grids=grids))
    return dict(item, package=first["package_hash"], tools=tools, samples=samples)
