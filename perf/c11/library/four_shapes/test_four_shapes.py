"""S11 checks against CPU-decoded reference observations. No reference files needed."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import pytest

from palladion.ir import container, schema_fb as fb

HERE = Path(__file__).resolve().parent
RELEASE = HERE.parents[3] / "build/release"
PX = 135  # pixels per scene unit at 1080p

# The movie's I-frames. Manim writes each play and wait to its own partial movie
# and concatenates them, so each marks where one starts (zero-based).
SEGMENTS = (0, 48, 126, 165, 184, 223, 272, 296, 389, 428, 535, 574, 662, 701, 789, 828, 916, 967, 1006, 1051,
            1081, 1126, 1150, 1195, 1208, 1253, 1257, 1317, 1395, 1539, 1575)
# Runs of frames that differ from the frame before: luma area-averaged to 480x270,
# more than 3 cells changing by more than 12 levels.
CHANGES = ((1, 5), (16, 18), (22, 22), (25, 29), (31, 32), (41, 42), (46, 46), (49, 120), (128, 158), (162, 162),
           (186, 216), (281, 288), (402, 424), (548, 569), (675, 696), (802, 823), (918, 966), (968, 986),
           (988, 1006), (1009, 1050), (1087, 1126), (1156, 1157), (1159, 1195), (1214, 1253), (1271, 1282),
           (1287, 1288), (1292, 1292), (1295, 1305), (1320, 1394), (1554, 1564))
# Frame 1450 at 1080p, stroke centrelines in pixel centres (column 0 is at 0.5):
# each card box's left, right, top and bottom, and the three cuts' columns.
BOXES = ((136.62, 406.36, 86.08, 345.92), (595.63, 865.31, 86.08, 345.92), (1054.69, 1324.37, 86.08, 345.92),
         (1513.64, 1783.38, 86.08, 345.92))
CUTS = (730.48, 1027.51, 1324.51)


def test_the_narration_clock_reproduces_every_play_and_wait_of_the_movie():
    from perf.c11.library.four_shapes.scene import FRAMES, schedule

    spans = schedule()
    assert sum(n for *_, n in spans) == FRAMES == 1584
    assert [s for _, s, _ in spans] == list(SEGMENTS)
    assert all(a + n == b for (_, a, n), (_, b, _) in zip(spans, spans[1:]))
    plays = [(s, n) for label, s, n in spans if label != "wait"]
    # A change at frame k is made by a play running through k; waits hold still.
    for a, b in CHANGES:
        assert any(s < a and b <= s + n for s, n in plays), (a, b)
    for s, n in plays:
        assert any(a <= s + n and b > s for a, b in CHANGES), s
    # Cue 1 falls inside the opening plays: the first sign line follows at once.
    assert spans[2] == ("intro0", 126, 39)


def _drawn(ir, shot, package, frame, env, scratch):
    """{key: draw} of the visible draws of `frame`, and the anonymous (glyph) count."""
    subprocess.run([ir, "snapshot", package, "--frame", str(frame), "-o", scratch], check=True, env=env)
    step = fb.FrameSnapshot.GetRootAs(scratch.read_bytes()).Overlay().Steps(0)
    keyed, glyphs = {}, 0
    for d in (step.Draws(i) for i in range(step.DrawsLength())):
        if d.Opacity() <= 0:
            continue
        key = shot.Composition().Nodes(shot.Entities(d.Entity()).Node()).Key()
        if key is None:
            glyphs += 1
        else:
            keyed[key.decode()] = d
    return keyed, glyphs


def _extent(draw, resources):
    """(x0, x1, y0, y1) of a path draw's points, in 1080p pixel coordinates."""
    geom = draw.Geometry()
    if draw.GeometryType() == 1:
        path = fb.PathGeometry()
        path.Init(geom.Bytes, geom.Pos)
        pts = fb.PathData.GetRootAs(resources[path.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
        xs, ys = pts[::2], pts[1::2]
    else:
        path = fb.InlinePath()
        path.Init(geom.Bytes, geom.Pos)
        xs, ys = zip(*((p.X(), p.Y()) for p in map(path.Points, range(path.PointsLength()))))
    a, b, c, d, e, f = (draw.Transform().M(k) for k in range(6))
    x = [960 + PX * (a * u + c * v + e) for u, v in zip(xs, ys)]
    y = [540 - PX * (b * u + d * v + f) for u, v in zip(xs, ys)]
    return min(x), max(x), min(y), max(y)


def test_built_shot_keeps_the_holds_layout_and_a_late_local_edit():
    ir = RELEASE / "cpp/ir/pld-ir"
    cli = RELEASE / "bin/palladion"
    daemon = RELEASE / "bin/palladiond"
    if not all(p.is_file() for p in (ir, cli, daemon)):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    from perf.c11.library.four_shapes.scene import schedule

    with TemporaryDirectory(dir="/tmp", prefix="s11-") as tmp:
        tmp = Path(tmp)
        rt = tmp / "rt"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(tmp / "cache"),
                   PALLADION_DAEMON=str(daemon))
        edited = tmp / "edited.py"
        source = (HERE / "scene.py").read_text()
        assert source.count("HIGHLIGHT_OPACITY = 0.55") == 1
        edited.write_text(source.replace("HIGHLIGHT_OPACITY = 0.55", "HIGHLIGHT_OPACITY = 0.8"))
        try:
            for script, out in ((HERE / "scene.py", tmp / "out"), (edited, tmp / "edit")):
                subprocess.run([sys.executable, "-B", script, "--build", "--no-cache", "--out", out],
                               check=True, env=env)
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env, check=True, timeout=60)
        package, revised = tmp / "out/scene.pldn", tmp / "edit/edited.pldn"
        data = container.read(package.read_bytes())
        shot = fb.ScenePackage.GetRootAs(data.ir)
        assert (shot.FrameRate().Num(), shot.FrameRate().Den()) == (30, 1)

        def keys(pkg):
            out = subprocess.check_output([ir, "keys", pkg, "--steps", "1"], env=env)
            return [json.loads(line)["frame_key"] for line in out.splitlines()]

        first, second = keys(package), keys(revised)
        assert len(first) == len(second) == 1584
        # Every picture change of the movie changes the frame; every wait is one frame.
        for a, b in CHANGES:
            assert all(first[k] != first[k - 1] for k in range(a, b + 1)), (a, b)
        for label, s, n in schedule():
            if label == "wait":
                assert len(set(first[s:s + n])) == 1, s
        # The edit reaches from the first highlight's play to the fade, not the 1006
        # frames before it nor the closing black hold.
        changed = [k for k, (x, y) in enumerate(zip(first, second)) if x != y]
        assert (changed[0], changed[-1], len(changed)) == (1006, 1574, 569)

        resources = dict(data.resources)
        scratch = tmp / "snapshot"
        intro, intro_glyphs = _drawn(ir, shot, package, 250, env, scratch)
        settled, _ = _drawn(ir, shot, package, 1450, env, scratch)
        black, black_glyphs = _drawn(ir, shot, package, 1583, env, scratch)
        assert intro_glyphs > 11 and not any(k.startswith(("box", "arc", "stretch")) for k in intro)
        assert not black and not black_glyphs
        assert {f"{p}{i}" for p in ("box", "stretch", "arc", "fp", "fpp") for i in range(4)} | {"cut0", "cut1", "cut2"} \
            <= settled.keys()
        # The movie's paint order where they cross: the highlights under the x axis,
        # the axis under the curve, the curve under the cuts.
        order = list(settled)
        assert max(order.index(f"stretch{i}") for i in range(4)) < order.index("x_axis") \
            < order.index("curve") < min(order.index(f"cut{i}") for i in range(3))
        # Layout against the movie: the boxes follow their cards' typeset bounds, which
        # sit 0.55 px inside the reference's at top and bottom.
        for i, ref in enumerate(BOXES):
            got = _extent(settled[f"box{i}"], resources)
            assert got[:2] == pytest.approx(ref[:2], abs=0.25)
            assert got[2:] == pytest.approx(ref[2:], abs=0.8)
        for i, column in enumerate(CUTS):
            x0, x1, _, _ = _extent(settled[f"cut{i}"], resources)
            assert x0 == x1 == pytest.approx(column, abs=0.25)
        # The four highlights meet at the cuts and span the axes.
        ends = [_extent(settled[f"stretch{i}"], resources)[:2] for i in range(4)]
        assert ends[0][0] == pytest.approx(433.5, abs=0.25) and ends[3][1] == pytest.approx(1621.5, abs=0.25)
        for (_, right), (left, _), column in zip(ends, ends[1:], CUTS):
            assert right == pytest.approx(column, abs=0.25) and left == pytest.approx(column, abs=0.25)
