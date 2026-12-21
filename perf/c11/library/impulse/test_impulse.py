"""Zero-based observations of the CPU-decoded S05 movie; the source is not needed to test the port."""

import hashlib
import subprocess
import sys

import numpy as np
import pytest

from palladion.ir import container, schema_fb as fb
from perf.c11 import suite
from perf.c11.library.impulse import scene


def test_impulse_and_momentum_do_not_share_one_value():
    rows = scene.simulate()
    # End of the off-screen "return", snap back to rest, then the first Euler step.
    assert rows[1755].cart > 7.69
    assert rows[1756].cart == pytest.approx(1.3)
    assert rows[1756].impulse == rows[1756].momentum == 0
    assert rows[1757].impulse == pytest.approx(6 / 630)
    assert rows[1757].live == pytest.approx(1.3 + 1.6 * 3 / 630**2)
    for i, label in [(1850, "0.87"), (2050, "2.74"), (2077, "3.00")]:
        assert f"{rows[i].impulse:.2f}" == f"{rows[i].momentum:.2f}" == label
        assert rows[i].pushing
    # t is clamped at .5 s; v takes a full 316th step. Fixing that in the port
    # would lose the final hundredth visible on the blue display in the release.
    for i in (2078, 2155, 2721):
        assert not rows[i].pushing
        assert f"{rows[i].impulse:.2f}" == "3.00"
        assert f"{rows[i].momentum:.2f}" == "3.01"


def test_cart_only_repaints_at_the_start_of_plays_and_waits():
    rows = scene.simulate()
    for start, end, px in [(36, 169, 1135.5), (169, 223, 1203.5), (974, 1199, 1613),
                           (1859, 1964, 1143.5), (2006, 2155, 1184.5), (2418, 2722, 1390.5)]:
        assert len({r.cart for r in rows[start:end]}) == 1
        assert 960 + 135 * rows[start].cart == pytest.approx(px, abs=1)
        assert rows[end - 1].live > rows[start].live
    assert rows[1783].impulse == rows[1784].impulse  # first dt of the pulse is zero

# The start of every play, including the one with no painted subject (right_side).
MOVIE = {"opening": 0, "system": 169, "law": 275, "accel": 477, "substitute": 732,
         "multiply": 902, "left_side": 1199, "right_side": 1274, "theorem": 1550,
         "surround": 1645, "compare": 1699, "return": 1735, "pulse_j": 1784,
         "pulse_p": 1826, "flashes": 1964, "net_force": 2155, "constant_mass": 2379}


@pytest.fixture(scope="module")
def package():
    if not all(p.is_file() for p in suite.TOOLS):
        pytest.skip("needs release pld-ir, palladion and palladiond")
    rel = "perf/c11/library/impulse/scene.py"
    digest = hashlib.sha256((suite.ROOT / rel).read_bytes()).hexdigest()
    with suite.private_build(dict(inputs={rel: digest}, script=rel)) as (root, script, env):
        subprocess.run([sys.executable, "-B", script, "--build", "--no-cache", "--out", root / "out"],
                       check=True, env=env)
        path = root / "out/scene.pldn"
        wire = container.read(path.read_bytes())
        pkg = fb.ScenePackage.GetRootAs(wire.ir)
        resources = dict(wire.resources)

        def snapshot(frame):
            dest = root / f"frame{frame}"
            subprocess.run([suite.IR, "snapshot", path, "--frame", str(frame), "-o", dest], check=True, env=env)
            step = fb.FrameSnapshot.GetRootAs(dest.read_bytes()).Overlay().Steps(0)
            draws = {}
            for i in range(step.DrawsLength()):
                d = step.Draws(i)
                if d.Opacity() <= 0:
                    continue
                node = pkg.Composition().Nodes(pkg.Entities(d.Entity()).Node())
                while not node.Key():
                    node = pkg.Composition().Nodes(node.Parent())
                geom = d.Geometry()
                if d.GeometryType() == fb.Geometry2D.PathGeometry:
                    path_data = fb.PathGeometry()
                    path_data.Init(geom.Bytes, geom.Pos)
                    points = fb.PathData.GetRootAs(resources[path_data.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
                else:
                    inline = fb.InlinePath()
                    inline.Init(geom.Bytes, geom.Pos)
                    points = np.array([(q.X(), q.Y()) for q in map(inline.Points, range(inline.PointsLength()))]).ravel()
                a, b, c, e, tx, ty = d.Transform().M()
                x, y = points[::2], points[1::2]
                pixels = np.stack([960 + 135 * (a * x + c * y + tx), 540 - 135 * (b * x + e * y + ty)], axis=1)
                draws.setdefault(node.Key().decode(), []).append(pixels)
            return draws

        yield pkg, snapshot


def test_plays_and_duration_on_the_solved_clock(package):
    pkg, _ = package
    timing, baked = pkg.Composition().Timing(), pkg.Baked()
    labels = [(timing.Intervals(i).Label() or b"").decode() for i in range(timing.IntervalsLength())]
    assert {k: baked.Solved(i).Start() for i, k in enumerate(labels) if k in MOVIE} == MOVIE
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (30, 1)
    assert max(baked.Solved(i).End() for i in range(baked.SolvedLength())) == 2722


def box(draws, name):
    points = np.concatenate([p for k, paths in draws.items() if k == name or k.startswith(name + ".") for p in paths])
    return (*points.min(axis=0), *points.max(axis=0))


# Edges of decoded ink (max channel > 50). Allow three pixels for the stroke and AA
# absent from the path points, and the SDK's typesetter in place of the producer's.
INK = {
    1219: {"l4": (54, 568, 462, 620)},
    1295: {"l4": (69, 570, 447, 618)},
    1800: {"label_j": (1132, 379, 1220, 417)},
    1842: {"label_p": (1521, 380, 1587, 416)},
    1850: {"bar_j": (1122, 828, 1230, 945), "bar_p": (1500, 828, 1608, 945),
           "number_j": (1116, 467, 1236, 491), "number_p": (1507, 462, 1682, 496)},
    1985: {"burst_j": (1046, 351, 1303, 608), "burst_p": (1437, 324, 1748, 634)},
    2721: {"declaration": (55, 36, 886, 85), "l1": (69, 166, 344, 212), "l2": (69, 261, 273, 361),
           "l3": (69, 409, 392, 509), "l4": (69, 570, 447, 618), "box": (45, 704, 396, 808),
           "caution1": (69, 855, 940, 900), "caution2": (69, 950, 362, 981),
           "cart": (1311, 177, 1470, 271), "label_j": (1138, 382, 1214, 415), "label_p": (1525, 383, 1583, 414),
           "number_j": (1116, 467, 1236, 491), "number_p": (1507, 462, 1678, 496),
           "bar_j": (1122, 540, 1230, 945), "bar_p": (1500, 538, 1608, 945)},
}


@pytest.mark.parametrize("frame", sorted(INK))
def test_movie_layout(package, frame):
    _, snapshot = package
    draws = snapshot(frame)
    for name, expected in INK[frame].items():
        assert box(draws, name) == pytest.approx(expected, abs=3), name


def test_arrow_and_displays_come_and_go_on_different_clocks(package):
    _, snapshot = package
    assert "number_j" not in snapshot(1755)
    first = snapshot(1756)
    assert "number_j" in first and "bar_j" not in first
    assert "bar_j" not in snapshot(1759) and "bar_j" in snapshot(1760)
    before, after = snapshot(2077), snapshot(2078)
    assert "force" in before and "force" not in after
    assert box(before, "number_p")[2] > box(after, "number_p")[2] + 2  # final 0 becomes a narrower 1
    assert box(after, "bar_j")[1] - box(after, "bar_p")[1] == pytest.approx(135 * 6 / 630, abs=0.01)
