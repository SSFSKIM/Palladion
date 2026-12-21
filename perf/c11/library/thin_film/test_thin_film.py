"""Time and geometry of the half-wave slide from the selected film."""
import importlib.util
from pathlib import Path

import numpy as np
import pytest

from perf.c11 import suite


def script():
    spec = importlib.util.spec_from_file_location("thin", Path(__file__).with_name("scene.py"))
    scene = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(scene)
    return scene


def test_the_wave_slides_not_stretches_and_meets_the_inversion():
    points = script().slide_points
    initial, middle, end = [np.array(points(x), float) for x in (0, .6, 1.2)]
    # Right end clips at 4.8 throughout; from the left edge the same
    # crests are 2.4 units apart and shift 0.6 at halfway.
    assert [p[-1, 0] for p in (initial, middle, end)] == pytest.approx([4.8]*3)
    assert [p[0, 0] for p in (initial, middle, end)] == pytest.approx([-4.8, -4.2, -3.6])
    for p in (initial, middle, end):
        assert np.allclose(p[:, 1], .6+.6*np.sin(2*np.pi*(p[:, 0]-p[0, 0])/2.4))
    assert np.allclose(end[:, 1], .6-.6*np.sin(2*np.pi*end[:, 0]/2.4))


def test_full_lesson_in_the_development_suite():
    shot, = suite.catalog(["thin_film"])["shots"]
    assert (shot["project"], shot["frames"], shot["split"]) == ("ap2-u14c05-thin-film", 1207, "development")


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_release_boundaries_survive_the_solve():
    from palladion.ir import container, schema_fb as fb
    shot, = suite.catalog(["thin_film"])["shots"]
    with suite.private_build(shot) as (root, path, env):
        suite._build(shot, path, root/"first", env)
        wire = container.read((root/"first/scene.pldn").read_bytes())
    pkg = fb.ScenePackage.GetRootAs(wire.ir, 0)
    timing, baked = pkg.Composition().Timing(), pkg.Baked()
    starts = {(timing.Intervals(i).Label() or b"").decode(): baked.Solved(i).Start()
              for i in range(timing.IntervalsLength())}
    assert [starts[k] for k in ("park", "trace", "invert", "dim", "slide", "brace", "identity",
                                "move", "rays", "law", "indices", "front", "back", "expand0",
                                "shrink0", "expand1", "shrink1", "flip", "no_flip", "answer")] == [
        0, 36, 72, 120, 135, 201, 280, 360, 390, 420, 529, 609, 722, 824, 842, 860, 878, 982, 1066, 1141]
