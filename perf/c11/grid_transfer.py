"""Predict CPU raster quality rankings at native size; no time, GPU or encode inference."""
import argparse
from collections import Counter, defaultdict
import gzip
import hashlib
import itertools
import json
from pathlib import Path
from statistics import mean
import subprocess
import tempfile

from . import parts, render_quality as rq, suite
from .evidence import require

HEIGHTS = (180, 1080, 2160)
PAIRS = tuple(itertools.combinations(HEIGHTS, 2))
METRICS = ("mse_code2", "max_abs_code", "over8", "mean_de", "max_de")
ARCHIVE = "a3d49975ef2355974ab3817b8df21ff796bfa9672208148be8a43bb31ac0f56b"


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
    return [(grid[a], grid[b]) for a, b in PAIRS]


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


def collect():
    rows = [measure(item) for item in draw()]
    require(all(r["tools"] == rows[0]["tools"] for r in rows), "different tools")
    return dict(tools=rows[0]["tools"], shots=[{k: v for k, v in r.items() if k != "tools"} for r in rows])


def load():
    raw = gzip.decompress(Path(__file__).with_name("grid-transfer.json.gz").read_bytes())
    require(hashlib.sha256(raw).hexdigest() == ARCHIVE, "different raster trial")
    return json.loads(raw)


def summarize(rows):
    status, by_origin = Counter(), defaultdict(list)
    errors = []
    worst = None
    for project, shot, frame, proxy, target in rows:
        decision = regret(proxy, target)
        status[decision["status"]] += 1
        if decision["extra"] is None:
            continue
        extra = decision["extra"]
        errors.append((extra, target["hybrid64"]-min(target.values())))
        by_origin[project].append(errors[-1])
        if worst is None or extra > worst["extra"]:
            worst = dict(shot=shot, frame=frame, proxy=proxy, target=target, extra=extra)

    def average(items, idx):
        return mean(t[idx] for t in items) if items else None

    def grouped(idx):
        return mean(average(g, idx) for g in by_origin.values()) if by_origin else None

    differences = [mean(a-b for a,b in group) for group in by_origin.values()]
    omit = [mean(differences[:i]+differences[i+1:]) for i in range(len(differences))] if len(differences) > 1 else []
    misses = sum(any(extra > 0 for extra, _ in g) for g in by_origin.values())
    return dict(status=status, origins_decided=len(by_origin), origins_with_misses=misses,
                drop_one_origin_delta=[min(omit), max(omit)] if omit else None, extra_mean=average(errors, 0),
                fixed_extra_mean=average(errors, 1), origin_extra_mean=grouped(0),
                origin_fixed_extra_mean=grouped(1), worst=worst)


def report(data):
    rows = data["shots"]
    require(len({r["name"] for r in rows}) == len(rows), "duplicate shot")
    evidence = {(pair, metric): [] for pair in PAIRS for metric in METRICS}
    refused, overflow, gaps = [], Counter(), Counter()
    for row in rows:
        name = row["name"]
        require([s["position"] for s in row["samples"]] == row["positions"] == positions(name, row["frames"]),
                "different positions")
        for sample in row["samples"]:
            require([g["height"] for g in sample["grids"]] == list(HEIGHTS), "different grids")
            index = sample["position"]
            for grid in sample["grids"]:
                if "refused" in grid:
                    refused.append([name, index, grid["height"], grid["refused"]])
                else:
                    require(set(grid["modes"]) == set(rq.MODES), "different modes")
                    for mode, info in grid["modes"].items():
                        if info["overflows"]:
                            overflow[f'{grid["height"]}:{mode}'] += 1
                        if info["gap_violations"]:
                            gaps[f'{grid["height"]}:{mode}'] += 1
            for metric in METRICS:
                pairs = compare({g["height"]: None if "refused" in g else {k: v[metric] for k, v in g["modes"].items()}
                                 for g in sample["grids"]})
                if pairs:
                    for pair, (proxy, target) in zip(PAIRS, pairs, strict=True):
                        evidence[pair, metric].append((row["project"], name, index, proxy, target))
    return dict(shots=len(rows), origins=len({s["project"] for s in rows}),
                positions=sum(len(r["samples"]) for r in rows), comparable=len(evidence[PAIRS[0], METRICS[0]]),
                refused=refused, frames_with_overflow=overflow, frames_with_gap_violations=gaps,
                pairs={f"{a}-{b}": {m: summarize(evidence[(a,b), m]) for m in METRICS} for a, b in PAIRS})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--collect", action="store_true", help="build and measure all selected positions")
    if parser.parse_args().collect:
        print(json.dumps(collect(), separators=(",", ":"), allow_nan=False))
    else:
        print(json.dumps(report(load()), indent=2))
