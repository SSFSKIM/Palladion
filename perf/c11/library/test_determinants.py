"""Two release scores, one linear-algebra chapter. Zero-based positions."""
import subprocess

import pytest

from perf.c11 import suite
from perf.c11.panel import motion_pair


@pytest.mark.parametrize("name", ["area_scale", "row_swap"])
def test_native_cut_uses_its_own_input_but_the_same_movie_and_edit(name, tmp_path):
    native = name + "_native"
    first, = suite.catalog([name])["shots"]
    second, = suite.catalog([native])["shots"]
    assert first["edit_sha256"] != second["edit_sha256"]
    assert first["edit"] == second["edit"]
    assert motion_pair.reference(first) == motion_pair.reference(second)
    with pytest.raises(ValueError):
        suite.catalog([name, native])
    script = suite.stage(second, tmp_path)
    original = script.read_bytes()
    suite.edit(second, script)
    assert script.read_bytes() != original


# Old release play starts and lengths, not rounded sentence times.
PLAYS = {
    "area_scale_native": {
        "plane": (0, 42), "shapes": (42, 72), "tile": (83, 113),
        "map": (113, 233), "square": (233, 257), "circle": (374, 416),
        "determinant": (505, 541), "clear": (595, 622),
    },
    "row_swap_native": {
        "rename": (0, 36), "pulse": (36, 72), "formula": (127, 157),
        "reject": (157, 175), "erase": (221, 245), "slots": (245, 293),
        "first": (398, 440), "identity": (493, 568), "one": (568, 598),
        "second": (694, 742), "restore": (742, 808), "area": (812, 836),
        "signed": (977, 1007), "ccw": (1060, 1099), "swap": (1190, 1256),
        "negative": (1256, 1280), "highlight": (1320, 1362),
    },
}


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
@pytest.mark.parametrize("name", PLAYS)
def test_solved_cues_and_paint_order(name):
    from palladion.ir import container, schema_fb as fb

    shot, = suite.catalog([name])["shots"]
    with suite.private_build(shot) as (root, script, env):
        suite._build(shot, script, root/"first", env)
        package = root/"first/scene.pldn"
        pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir)
        timing, baked = pkg.Composition().Timing(), pkg.Baked()
        spans = {(timing.Intervals(i).Label() or b"").decode():
                 (baked.Solved(i).Start(), baked.Solved(i).End())
                 for i in range(timing.IntervalsLength())}
        assert PLAYS[name].items() <= spans.items()

        def layers(frame):
            path = root/str(frame)
            subprocess.run([suite.IR, "snapshot", package, "--frame", str(frame), "-o", path],
                           check=True, env=env)
            step = fb.FrameSnapshot.GetRootAs(path.read_bytes()).Overlay().Steps(0)
            visible = []
            for i in range(step.DrawsLength()):
                draw = step.Draws(i)
                p = fb.SolidPaint()
                p.Init(draw.Paint().Bytes, draw.Paint().Pos)
                color = p.Color()
                if draw.Opacity() > 0 and color.W() > 0:
                    rgb = tuple(round(v()*255) for v in (color.X, color.Y, color.Z))
                    visible.append((rgb, draw.Stroke() is not None))
            return visible

        white = (255, 255, 255)
        if name == "row_swap_native":
            # The white arc is over the fill on both sides of the reversal.
            for frame, fill in [(1189, (255, 212, 59)), (1190, (255, 212, 59)), (1377, (255, 107, 107))]:
                order = layers(frame)
                assert order.index((white, True)) > order.index((fill, False))
        else:
            # During the map the plane passes over the header, not behind it.
            for frame in (112, 113, 319):
                order = layers(frame)
                grid_on_top = order.index(((138, 143, 152), True)) > order.index((white, False))
                assert grid_on_top == (frame >= 113)
