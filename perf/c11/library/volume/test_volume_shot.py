"""S15_Volume: movie clock, evaluated stage and fixed-frame ink. CPU only."""
from itertools import product
import json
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

# The fourteen plays in the released 1080p30 shot; gaps are waits, not shortened plays.
PLAYS = [(0, 48), (84, 126), (126, 162), (162, 192), (382, 430), (438, 474), (474, 510),
         (510, 558), (558, 582), (582, 606), (634, 658), (774, 798), (798, 888), (1073, 1100)]


def test_the_source_is_the_frozen_camera_draw():
    ref = json.loads((HERE / "source.json").read_bytes())
    panel = json.loads((HERE.parents[1] / "panel/manifest.json").read_bytes())
    movie, = (s for s in panel["development"]["shots"] if s["slot"] == "camera")
    for field in ("project", "scene", "frames"):
        assert ref[field] == movie[field]
    hashes = ref["origin"]["sha256"]
    assert hashes["scenes.py"] == movie["script_sha256"]
    assert hashes[f"media/videos/scenes/1080p30/{movie['scene']}.mp4"] == movie["movie_sha256"]


@pytest.fixture(scope="module")
def shot():
    ir, cli, daemon = RELEASE / "cpp/ir/pld-ir", RELEASE / "bin/palladion", RELEASE / "bin/palladiond"
    if not all(p.is_file() for p in (ir, cli, daemon)):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    with TemporaryDirectory(dir="/tmp", prefix="s15-") as tmp:
        rt, out = Path(tmp) / "rt", Path(tmp) / "out"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(daemon), PALLADION_SELF_CHECK="1")
        try:
            subprocess.run([sys.executable, "-B", HERE / "scene.py", "--build", "--out", out], check=True, env=env)
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env, check=True, timeout=60)
        package = out / "scene.pldn"
        data = container.read(package.read_bytes())
        pkg = fb.ScenePackage.GetRootAs(data.ir)
        comp = pkg.Composition()

        def owner(draw):
            node = comp.Nodes(pkg.Entities(draw.Entity()).Node())
            while not node.Key():
                node = comp.Nodes(node.Parent())
            return node.Key().decode()

        pictures = {}
        for frame in (48, 83, 84, 85, 126, 192, 430, 474, 510, 558, 690, 798, 843, 918, 930, 1073, 1087, 1102):
            path = out / "snap"
            subprocess.run([ir, "snapshot", package, "--frame", str(frame), "-o", path], check=True, env=env)
            snap = fb.FrameSnapshot.GetRootAs(path.read_bytes())
            stage = snap.Tier1()
            draws = {owner(d): d for d in map(stage.Draws, range(stage.DrawsLength()))}
            pictures[frame] = (snap, draws)
        return pkg, pictures, owner, dict(data.resources)


def test_solved_movie_clock(shot):
    pkg = shot[0]
    baked = pkg.Baked()
    spans = {(baked.Solved(i).Start(), baked.Solved(i).End()) for i in range(baked.SolvedLength())}
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (30, 1)
    assert max(end for start, end in spans) == 1103
    assert not set(PLAYS) - spans


def _basis(draws):
    # The three coloured strokes are unit cylinders along local +Z. Their evaluated
    # model columns give the three directed edges independently of the camera.
    models = [np.array(draws[f"basis{i}"].Model(0).M()).reshape(4, 4).T for i in range(3)]
    assert all(np.allclose(m[:3, 3], models[0][:3, 3]) for m in models)
    return models[0][:3, 3], np.array([m[:3, 2] for m in models])


def test_gold_edges_clear_the_basis_tubes_without_moving_in_projection(shot):
    for frame in (192, 430, 690, 843, 930):
        snap, draws = shot[1][frame]
        view = np.array(snap.View().Steps(0).ViewFromWorld().M()).reshape(4, 4).T
        for i in range(3):
            a, b = [np.array(draws[k].Model(0).M()).reshape(4, 4).T for k in (f"basis{i}", f"edge{i}00")]
            shift = b[:3, 3] - a[:3, 3]
            gap = np.linalg.norm(np.cross(a[:3, 2], shift)) / np.linalg.norm(a[:3, 2])
            assert gap > np.linalg.norm(a[:3, 0]) + np.linalg.norm(b[:3, 0]), (frame, i)
            for z in (0, 1):
                p, q = [view @ mat @ [0, 0, z, 1] for mat in (a, b)]
                assert p[2] < q[2] < 0
                np.testing.assert_allclose(p[:2]/p[2], q[:2]/q[2], atol=1e-6)


def test_real_solid_deforms_and_highlights_only_the_height_step(shot):
    pictures = shot[1]
    rows = np.array([[2., 0., 0.], [1., 2., 0.], [.5, .5, 1.5]])
    for f, volume in [(192, 6), (430, 1), (474, 2), (510, 4), (558, 6), (918, 6)]:
        _, draws = pictures[f]
        _, edges = _basis(draws)
        assert np.linalg.det(edges / 1.4) == pytest.approx(volume, abs=1e-5)
        for i in range(6):
            face = draws[f"face{i}"]
            assert face.Translucent() and face.DoubleSided()
            assert face.Material().BaseColor().W() == pytest.approx(.18)
            assert face.GeometryType() == fb.Tier1Geometry.KernelGeometry
            if i % 2:  # offset faces depend on all nine changing coordinates
                g, geom = fb.KernelGeometry(), face.Geometry()
                g.Init(geom.Bytes, geom.Pos)
                np.testing.assert_allclose(np.sort(g.ParamsAsNumpy()), np.sort(edges.ravel() / 1.4), atol=1e-5)
    for f, expected in [(192, rows), (430, np.eye(3)), (843, (rows + rows.T) / 2), (918, rows.T)]:
        np.testing.assert_allclose(_basis(pictures[f][1])[1], 1.4 * expected, atol=1e-5)
    assert "face0" not in pictures[126][1]
    assert "basis0" not in pictures[48][1]
    assert "base" not in pictures[510][1]
    assert pictures[690][1]["base"].Material().BaseColor().W() == pytest.approx(.35)
    assert "height0" in pictures[690][1]
    assert not {"base", "height0"} & pictures[798][1].keys()
    assert 0 < pictures[1087][1]["face0"].Material().BaseColor().W() < .18
    assert not pictures[1102][1]


def test_linear_materials_recover_the_movies_flat_tints(shot):
    # The original blends in sRGB. In the interior the camera sees two gold
    # faces over black, with the base just inside the lower face, when present.
    stage = shot[1][690][1]

    def stack(*keys):
        rgb = np.zeros(3)
        for key in keys:
            c = stage[key].Material().BaseColor()
            rgb = (1 - c.W()) * rgb + c.W() * np.array([c.X(), c.Y(), c.Z()])
        return 255 * np.where(rgb <= .0031308, 12.92 * rgb, 1.055 * rgb**(1 / 2.4) - .055)

    # Median in 10x10 patches at (900,500) and (920,720), frame 690; allow codec loss.
    assert stack("face0", "face1") == pytest.approx((83, 69, 17), abs=3)
    assert stack("face0", "base", "face1") == pytest.approx((101, 112, 47), abs=3)


def test_camera_projects_into_movie_and_stops_during_the_narration_hold(shot):
    pictures = shot[1]
    def view_at(f):
        return pictures[f][0].View().Steps(0).ViewFromWorld().M()

    assert view_at(83) == view_at(84) != view_at(85)
    # Measured envelope of the gold outlines in two decoded 1080p frames.
    for f, ink in [(690, (714, 334, 1214, 806)), (930, (850, 246, 1240, 608))]:
        snap, draws = pictures[f]
        cam = snap.View().Steps(0)
        assert cam.Projection() == fb.Projection.Perspective
        view = np.array(cam.ViewFromWorld().M()).reshape(4, 4).T
        origin, edges = _basis(draws)
        vertices = origin + np.array(list(product((0, 1), repeat=3))) @ edges
        x, y, z = (vertices @ view[:3, :3].T + view[:3, 3]).T
        scale = -540 / (math.tan(cam.VerticalFov() / 2) * z)
        px, py = 960 + scale * x, 540 - scale * y
        # Compare vertices to ink, allowing the stroke's miter (at the lower
        # left corner in 930 a single column of gold extends three pixels).
        assert (px.min(), py.min(), px.max(), py.max()) == pytest.approx(ink, abs=4)
    assert view_at(918) == view_at(930) == view_at(1073)


def test_fixed_labels_match_the_movie_and_exit(shot):
    _, pictures, owner, resources = shot

    def ink(frame, key):
        step = pictures[frame][0].Overlay().Steps(0)
        points = []
        for d in map(step.Draws, range(step.DrawsLength())):
            if not d.Opacity() or not owner(d).startswith(key):
                continue
            geom, path = d.Geometry(), fb.PathGeometry()
            path.Init(geom.Bytes, geom.Pos)
            p = fb.PathData.GetRootAs(resources[path.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
            x, y = p[::2], p[1::2]
            a, b, c, e, tx, ty = d.Transform().M()
            points.append([960 + 135 * (a*x + c*y + tx), 540 - 135 * (b*x + e*y + ty)])
        if points:
            x, y = np.concatenate(points, axis=1)
            return x.min(), y.min(), x.max(), y.max()

    # Movie RGB max > 50, exclusive high edges. Static, fully revealed labels.
    for frame, label, rect in [(48, "matrix", (54, 54, 527, 297)), (690, "volume", (1579, 67, 1853, 107)),
                               (690, "identity", (1633, 147, 1853, 204)), (690, "product", (1373, 251, 1853, 294)),
                               (690, "sign", (1350, 341, 1853, 386)), (930, "columns", (1002, 980, 1853, 1013))]:
        assert ink(frame, label) == pytest.approx(rect, abs=5)
    assert ink(48, "matrix") == ink(930, "matrix")
    assert ink(690, "columns") is None and ink(930, "product") is None
    assert pictures[1102][0].Overlay().Steps(0).DrawsLength() == 0
