"""S15 checks against CPU-decoded reference observations. No reference files needed."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import pytest

from palladion.ir import container, schema_fb as fb

HERE = Path(__file__).resolve().parent
RELEASE = HERE.parents[3] / "build/release"

# Frame of each newly visible tally in the 1080p30 movie; row order is
# toward, stationary, away. In particular these keep counting after the stop.
TALLIES = (
    [179, 196, 213, 230, 247, 264, 282, 299, 316, 333, 350, 367, 384, 401, 418, 436,
     454, 471, 488, 506, 523, 540, 558, 576, 593, 611, 632, 656, 680, 704, 728, 752,
     776, 801, 826, 851, 877, 902, 926, 950, 974, 998, 1022, 1046, 1070, 1094],
    [191, 215, 239, 263, 287, 311, 335, 359, 383, 407, 432, 457, 481, 505, 529, 554,
     579, 604, 629, 653, 677, 701, 725, 749, 773, 798, 823, 848, 873, 899, 923, 947,
     971, 995, 1019, 1043, 1067, 1091],
    [195, 235, 276, 316, 356, 397, 438, 479, 520, 561, 603, 635, 659, 683, 707,
     731, 755, 779, 804, 829, 854, 880, 905, 929, 953, 977, 1001, 1025, 1049, 1073, 1097],
)


def test_crossings_and_flashes_run_on_the_play_clock_not_wall_time():
    from perf.c11.library.physics.scene import motion

    samples, arrivals = motion()
    assert arrivals == TALLIES
    assert len(samples) == 1110
    for i, row in enumerate(arrivals):
        # At a play boundary a full-strength flash can persist for two
        # consecutive frames (away, 854–855); count the rising edge once.
        strengths = [sample[2 + i] for sample in samples]
        assert [n for n in range(179, len(samples)) if strengths[n - 1] < strengths[n] == 1] == row
    # Source holds during each play's zero step; it is not a frozen end card.
    assert samples[29][0] == samples[30][0]
    assert samples[29][2:] == (0, 0, 0) and samples[30][2:] == (1, 1, 1)
    assert samples[-1][0] > samples[899][0]
    assert samples[-1][1] == samples[630][1] == pytest.approx(4.36161, abs=1e-5)


def test_built_shot_keeps_the_pulses_labels_and_last_hold():
    ir = RELEASE / "cpp/ir/pld-ir"
    cli = RELEASE / "bin/palladion"
    daemon = RELEASE / "bin/palladiond"
    if not all(p.is_file() for p in (ir, cli, daemon)):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    with TemporaryDirectory(dir="/tmp", prefix="s15-") as tmp:
        rt, out = Path(tmp) / "rt", Path(tmp) / "out"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(daemon))
        try:
            subprocess.run([sys.executable, "-B", HERE / "scene.py", "--build", "--out", out],
                           check=True, env=env)
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env, check=True, timeout=60)
        package = out / "scene.pldn"
        data = container.read(package.read_bytes())
        shot = fb.ScenePackage.GetRootAs(data.ir)
        assert (shot.FrameRate().Num(), shot.FrameRate().Den()) == (30, 1)
        baked = shot.Baked()
        assert max(baked.Solved(i).End() for i in range(baked.SolvedLength())) == 1110

        def drawing(frame):
            snap = out / "snapshot"
            subprocess.run([ir, "snapshot", package, "--frame", str(frame), "-o", snap], check=True, env=env)
            step = fb.FrameSnapshot.GetRootAs(snap.read_bytes()).Overlay().Steps(0)
            return {shot.Composition().Nodes(shot.Entities(d.Entity()).Node()).Key(): d
                    for d in (step.Draws(i) for i in range(step.DrawsLength())) if d.Opacity() > 0}

        first, moving, last = (drawing(f) for f in (0, 532, 1109))
        assert b"source" not in first and b"source" in moving
        assert b"rule2" not in moving and b"rule2" in last
        # The reference's 1080p ink extents, not the point size: using that
        # number alone with the SDK's different font shrinks the listeners' labels.
        resources = dict(data.resources)

        def span(draw, axis):
            geom = draw.Geometry()
            path = fb.PathGeometry()
            path.Init(geom.Bytes, geom.Pos)
            points = fb.PathData.GetRootAs(resources[path.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
            a, b, c, d, _, _ = draw.Transform().M()
            v = points[::2] * (a, b)[axis] + points[1::2] * (c, d)[axis]
            return (v.max() - v.min()) * 135

        assert span(last[b"label0"], 0) == pytest.approx(390, abs=8)
        assert span(last[b"rule0"], 1) == pytest.approx(57, abs=3)
        for frame, picture in [(532, moving), (1109, last)]:
            assert len([k for k in picture if k and k.startswith(b"crest")]) >= 19
            for i, row in enumerate(TALLIES):
                ticks = [k for k in picture if k and k.startswith(f"tick{i}-".encode())]
                assert len(ticks) == sum(f <= frame for f in row)
