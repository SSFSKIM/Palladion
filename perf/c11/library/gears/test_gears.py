"""S02 checks against CPU-decoded observations of the movie. No reference files needed."""
import math
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import numpy as np
import pytest

from palladion.ir import container, schema_fb as fb

HERE = Path(__file__).resolve().parent
RELEASE = HERE.parents[3] / "build/release"

# First frame of each play in the 1080p30 movie (zero-based): Manim's alpha 0, where the
# decoded frame steps by a few codes. The movie has 1606 frames.
MOVIE = {"pulse_x3": 9, "row_out": 99, "pulse_inside": 132, "x_in": 199, "u_in": 239, "arrow2_in": 308,
         "y_in": 332, "brace_in": 420, "park": 470, "train_in": 600, "mesh1_in": 642, "mesh2_in": 772,
         "train_brace_in": 913, "mesh1_pulse": 1043, "mesh2_pulse": 1070, "whole_pulse": 1097, "dy_du_in": 1163,
         "du_dx_in": 1217, "dy_dx_in": 1280, "dy_du_pulse": 1414, "du_dx_pulse": 1447}
# Ink boxes (x0, y0, x1, y1) at 1080p where any channel exceeds 50, in movie frames 0, 466
# (the braced chain), 633 (the train landed, unturned) and 1605 (the last).
INK = {
    0: {"title": (758, 102, 1162, 181), "times3": (918, 381, 1002, 428), "ans_l": (368, 580, 729, 648),
        "ans_r": (1208, 580, 1536, 648), "question": (647, 840, 1273, 875)},
    466: {"chain.x": (515, 349, 603, 434), "chain.u": (756, 341, 1050, 442), "chain.y": (1203, 333, 1406, 450),
          "brace": (516, 475, 1404, 512), "stages": (763, 531, 1157, 566)},
    633: {"gear": (83, 450, 771, 832)},
    1605: {"chain": (39, 39, 530, 105), "mesh1": (382, 377, 452, 415), "mesh2": (648, 377, 718, 415),
           "train_brace": (85, 858, 769, 895), "whole": (388, 916, 466, 958), "leibniz": (1203, 408, 1676, 577)},
}


@pytest.fixture(scope="module")
def shot():
    ir, cli, daemon = RELEASE / "cpp/ir/pld-ir", RELEASE / "bin/palladion", RELEASE / "bin/palladiond"
    if not all(p.is_file() for p in (ir, cli, daemon)):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    with TemporaryDirectory(dir="/tmp", prefix="s02-") as tmp:
        rt, out = Path(tmp) / "rt", Path(tmp) / "out"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(daemon))
        try:
            subprocess.run([sys.executable, "-B", HERE / "scene.py", "--build", "--out", out], check=True, env=env)
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env, check=True, timeout=60)
        package = out / "scene.pldn"
        data = container.read(package.read_bytes())
        pkg = fb.ScenePackage.GetRootAs(data.ir)
        comp = pkg.Composition()
        resources = dict(data.resources)

        def owner(node):
            while not node.Key():
                node = comp.Nodes(node.Parent())
            return node.Key().decode()

        frames = {}
        for frame in (*INK, 634, 641, 642, 643, 1000):
            snap = Path(tmp) / f"snapshot{frame}"
            subprocess.run([ir, "snapshot", package, "--frame", str(frame), "-o", snap], check=True, env=env)
            step = fb.FrameSnapshot.GetRootAs(snap.read_bytes()).Overlay().Steps(0)
            draws = {}
            for d in (step.Draws(i) for i in range(step.DrawsLength())):
                if d.Opacity() <= 0:
                    continue
                geom = d.Geometry()
                if d.GeometryType() == fb.Geometry2D.PathGeometry:
                    path = fb.PathGeometry()
                    path.Init(geom.Bytes, geom.Pos)
                    points = fb.PathData.GetRootAs(resources[path.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
                else:  # evaluated for this frame: a partial reveal, a morph
                    path = fb.InlinePath()
                    path.Init(geom.Bytes, geom.Pos)
                    points = np.array([(q.X(), q.Y()) for q in map(path.Points, range(path.PointsLength()))]).ravel()
                m = d.Transform().M()
                draws.setdefault(owner(comp.Nodes(pkg.Entities(d.Entity()).Node())), []).append((points, m))
            frames[frame] = draws
        yield pkg, frames


def _box(draws):
    """1080p pixel box of the drawn paths: 135 px a unit, origin at the centre, y down."""
    xs, ys = [], []
    for points, (a, b, c, e, tx, ty) in draws:
        x, y = points[::2], points[1::2]
        xs.append(960 + 135 * (a * x + c * y + tx))
        ys.append(540 - 135 * (b * x + e * y + ty))
    xs, ys = np.concatenate(xs), np.concatenate(ys)
    return xs.min(), ys.min(), xs.max(), ys.max()


def test_each_play_starts_at_its_cue_and_the_full_movie_is_present(shot):
    pkg, _ = shot
    timing, baked = pkg.Composition().Timing(), pkg.Baked()
    labels = [(timing.Intervals(i).Label() or b"").decode() for i in range(timing.IntervalsLength())]
    starts = {k: baked.Solved(i).Start() for i, k in enumerate(labels) if k in MOVIE}
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (30, 1)
    assert max(baked.Solved(i).End() for i in range(baked.SolvedLength())) == 1606
    assert starts == MOVIE


def test_library_uses_the_frozen_unfiltered_movie_not_an_approximate_duration():
    import json
    from perf.c11 import revision
    ref = json.loads((HERE/"source.json").read_bytes())
    census = HERE.parents[1]/"panel/population.jsonl"
    chapter, = (c for c in map(json.loads, census.read_bytes().splitlines()) if c["project"] == ref["project"])
    selected, = (s for s in chapter["shots"] if s["scene"] == ref["scene"])
    assert ref["movie_sha256"] == selected["movie_sha256"] and ref["script_sha256"] == chapter["script_sha256"]
    shot = revision._shot("gears")
    assert shot["frames"] == ref["frames"] == selected["frames"]
    audit = json.loads((HERE/"motion.json").read_bytes())
    assert audit["movie_sha256"] == selected["movie_sha256"]
    assert audit["input_sha256"] == shot["input_sha256"]
    assert list(map(sum, audit["reference_to_port"])) == [236, 415, 954]  # independent native census


def test_gears_follow_movie_steps_about_fixed_axles_two_and_four_times_as_fast(shot):
    from perf.c11.library.gears.scene import LAND, W1

    _, frames = shot
    rates = (W1, -2 * W1, 4 * W1)
    axles = []
    for g, w in enumerate(rates, 1):
        poses = {}
        # Number of moving intervals in the decoded reference since the train landed.
        for f, steps in ((633, 0), (634, 1), (641, 8), (642, 8), (643, 9), (1000, 362), (1605, 954)):
            parts = [k for k in frames[f] if k.startswith(f"gear{g}.")]
            assert len(parts) == {1: 25, 2: 15, 3: 10}[g]  # body, teeth, hub, three spokes
            ms = {tuple(np.round(m, 12)) for k in parts for _, m in frames[f][k]}
            (a, b, c, e, tx, ty), = ms  # one rigid turn for the whole gear
            poses[f] = (math.atan2(b, a), (tx, ty))
            want = w * steps / 30
            assert math.remainder(poses[f][0] - want, math.tau) == pytest.approx(0, abs=1e-6)  # float32 draws
        assert LAND == 633 / 30 and poses[633][0] == 0  # train just landed
        assert len({p[1] for p in poses.values()}) == 1  # the axle never moves
        axles.append(poses[633][1])
    # Meshed centres on one line: big to middle 2.11 units. The small gear's box is centred
    # on the mesh distance, 1.135 units on, and its five teeth reach 0.425 right of its axle
    # but 0.404 left, so the axle sits 0.0106 short of it, as in the movie.
    (x1, y1), (x2, y2), (x3, y3) = axles
    assert (x2 - x1, y1, y2, y3) == pytest.approx((2.11, -0.75, -0.75, -0.75), abs=1e-6)
    assert x3 - x2 == pytest.approx(1.135 - 0.010575, abs=1e-5)


@pytest.mark.parametrize("movie_frame", sorted(INK))
def test_layout_matches_the_movies_ink(shot, movie_frame):
    _, frames = shot
    draws = frames[movie_frame]
    for name, (x0, y0, x1, y1) in INK[movie_frame].items():
        group = [d for k, ds in draws.items() if k.startswith(name) for d in ds]
        bx0, by0, bx1, by1 = _box(group)
        # Paths without their stroke width or antialiasing: within 3 px of the ink, and the
        # centre within 1.5 px.
        assert (bx0, by0, bx1, by1) == pytest.approx((x0, y0, x1, y1), abs=3), name
        assert ((bx0 + bx1) / 2, (by0 + by1) / 2) == pytest.approx(((x0 + x1) / 2, (y0 + y1) / 2), abs=1.5), name
