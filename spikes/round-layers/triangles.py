"""The same see-through balls as triangles, in the engine as it is, beside the times of the layers.

    tools/env python3 spikes/round-layers/triangles.py scene SPEC --wire FILE
    tools/env python3 spikes/round-layers/triangles.py times TREE...    each a built tree with pld-frame-stages and pld-ir

SPEC   balls:N    N balls, each over the whole picture: 2 N shells in every pixel
       cloud:N    N small balls that drift, as in the shot `forces`: 0.47 of them over a pixel for each hundred
       shells:K   one glow as authors build it, K nested shells of little opacity over the whole picture
       none:0     the wall behind them alone
"""
import json
import math
import os
import subprocess
import sys
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
FOV = math.radians(40)


def icosphere(cuts):
    g = (1 + 5**.5) / 2
    v = np.array([(-1, g, 0), (1, g, 0), (-1, -g, 0), (1, -g, 0), (0, -1, g), (0, 1, g), (0, -1, -g), (0, 1, -g), (g, 0, -1), (g, 0, 1), (-g, 0, -1), (-g, 0, 1)])
    f = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9),
         (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    points, triangles, seen = [], [], {}

    def add(p):
        p = p / np.linalg.norm(p)
        k = tuple(np.round(p, 6))
        if k not in seen:
            seen[k] = len(points)
            points.append(p)
        return seen[k]

    for a, b, c in f:
        at = {(i, j): add((v[a] * (cuts - i - j) + v[b] * i + v[c] * j) / cuts) for i in range(cuts + 1) for j in range(cuts + 1 - i)}
        for i in range(cuts):
            for j in range(cuts - i):
                triangles.append((at[i, j], at[i + 1, j], at[i, j + 1]))
                if i + j < cuts - 1:
                    triangles.append((at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]))
    return np.array(points), np.array(triangles)


def cloud(count):
    """Middles, radii and drifts: small balls through the view's volume, 1.0 world unit about 150 pixels at 1080p."""
    r = np.random.default_rng(12)
    y = r.uniform(8, 14, count)
    down = math.tan(FOV / 2)
    c = np.stack([r.uniform(-1, 1, count) * y * down * 16 / 9, y, r.uniform(-1, 1, count) * y * down], 1)
    return c, r.uniform(.35, .75, count), r.normal(size=(count, 3)) * .6, r.uniform(.1, .9, (count, 3))


def scene(spec):
    sys.path[:0] = [str(ROOT / "python")]
    from palladion import expr as E
    from palladion.core import Camera, Light, Scene, Surface
    kind, n = spec.split(":")
    n = int(n)
    s = Scene(fps=60, key="round", background=(.01, .012, .02))
    s.timeline = s.beat(4.)
    now = E.time()
    wall = Surface(positions=np.array([(-60, 60, -40), (60, 60, -40), (60, 60, 40), (-60, 60, 40)], float), indices=[(0, 1, 2), (0, 2, 3)], double_sided=True, key="wall")
    wall.base_color, wall.roughness = (.2, .2, .22), .9
    add = [wall]

    def put(shape, at, r, drift, colour, opacity, key):
        b = Surface(positions=shape[0], indices=shape[1], normals=shape[0], double_sided=True, key=key)
        b.translation = tuple(float(at[i]) + float(drift[i]) * now for i in range(3))
        b.scale, b.base_color, b.roughness, b.opacity = (float(r),) * 3, tuple(map(float, colour)), .35, float(opacity)
        add.append(b)

    r = np.random.default_rng(7)
    if kind == "balls":
        shape = icosphere(24)
        for i in range(n):
            put(shape, (r.uniform(-.4, .4), 10 + r.uniform(-.7, .7), r.uniform(-.4, .4)), 9, (.5, .1, .25), r.uniform(.2, 1, 3), .14, f"b{i}")
    elif kind == "cloud":
        shape = icosphere(8)
        for i, (c, q, d, col) in enumerate(zip(*cloud(n))):
            put(shape, c, q, d, col, .14, f"b{i}")
    elif kind == "shells":
        shape = icosphere(24)
        for i in range(n):
            put(shape, (0, 10, 0), 9.3 - 1.5 * i / n, (.5, .1, .25), (.9, .6, .3), .02, f"b{i}")
    s.add(*add)
    sun = Light(key="sun")
    sun.rotation, sun.illuminance, sun.color = (.30, .42, 0., math.sqrt(1 - .30**2 - .42**2)), 4.2, (1., .93, .82)
    sky = Light(kind="environment", key="sky")
    sky.illuminance, sky.color = .30, (.55, .70, 1.)
    eye = Camera(key="eye")
    eye.vertical_fov, eye.rotation = FOV, (math.sqrt(.5), 0., 0., math.sqrt(.5))
    s.add(sun, sky, eye)
    return s


SPECS = ["none:0", "balls:1", "balls:2", "balls:4", "balls:8", "cloud:20", "cloud:100", "cloud:400", "shells:12"]


def make(tree, into):
    for spec in SPECS:
        wire, at = into / f"{spec}.wire", into / f"{spec}.pldn"
        if at.exists():
            continue
        subprocess.run([sys.executable, __file__, "scene", spec, "--wire", wire], check=True)
        subprocess.run([Path(tree) / "build/release/cpp/ir/pld-ir", "build", wire, "-o", at], check=True, stdout=subprocess.DEVNULL)
        wire.unlink()


def power():
    return subprocess.run(["nvidia-smi", "--query-gpu=clocks.sm,power.draw", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout.strip()


def times(*trees):
    """One line a tree, scene, size and shutter: GPU ms a frame, with no encoder."""
    made = Path(os.environ["ROUND"]) / "packages"
    meter = [str(ROOT / "tools/measure"), "--quiet-gpu"] if os.environ.get("LOCK", "1") == "1" else []   # the lock for one run at a time
    done = {json.loads(x)["name"] for x in Path(os.environ["ROWS"]).read_text().splitlines()} if Path(os.environ.get("ROWS", "/none")).exists() else set()
    made.mkdir(exist_ok=True)
    make(trees[0], made)
    only = os.environ.get("ONLY", "")
    for size in ((1920, 1080), (3840, 2160)):
        for steps in ("1", "8v"):
            for spec in SPECS:
                for tree in trees:
                    name = f"{Path(tree).name}|{spec}|{size[1]}|{steps}"
                    if only not in name or name in done:
                        continue
                    for _ in range(400):                      # refused while others' programs run: wait for a gap
                        r = subprocess.run([*meter, Path(tree) / "build/release/bin/pld-frame-stages", os.environ.get("MODE", "held"), made / f"{spec}.pldn", "20", "120", *map(str, size), steps],
                                           capture_output=True, text=True)
                        if r.returncode != 75:
                            break
                        time.sleep(15)
                    if r.returncode:
                        print(json.dumps({"name": name, "failed": r.stderr[-300:]}), file=sys.stderr, flush=True)
                        continue
                    print(json.dumps({"name": name, **json.loads(r.stdout), "power": power()}), flush=True)


if __name__ == "__main__":
    if sys.argv[1] == "scene":
        scene(sys.argv[2]).write_wire(Path(sys.argv[4]))
    else:
        times(*sys.argv[2:])
