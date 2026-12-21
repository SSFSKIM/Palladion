"""S09: the secants, the released 30 Hz sweep and the last change of digit."""
import numpy as np
import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline.tests.wiremodel import Model
from perf.c11 import suite
from perf.c11.library.tangent.native import scene as shot


@pytest.mark.parametrize("h,speed,right", [
    (1., 25., 3.43), (.5, 22.5, 3.05), (.1, 20.5, 2.65), (.02, 20.1, 2.57),
])
def test_secants_measure_speed_in_data_space_and_stop_inside_the_axes(h, speed, right):
    ax = P.Axes(x_range=[0, 3.5, 1], y_range=[0, 58, 10], x_length=5.4, y_length=4.3)
    line = shot.secant(ax, h)
    assert shot.speed(h) == pytest.approx(speed)
    np.testing.assert_allclose(line.get_start(), ax.c2p(1.4, 20 - .6 * speed))
    np.testing.assert_allclose(line.get_end(), ax.c2p(right, 20 + (right - 2) * speed))


def test_sweep_hits_the_movie_readout_then_morphs_the_last_tenth():
    # The wire exposes the actual rate curves without a renderer or a font install.
    with using_measure_provider(FakeStructures()):
        scene = shot.build()
        assert scene.frame_clock == "exact"
        m = Model(scene.to_wire())
    tracker = (m.node("window"), fb.PropertyId.Value)
    half, tenth, reset, sweep = m.clips(*tracker)
    state = m.base[tracker]
    for move, speed in [(half, 22.5), (tenth, 20.5), (reset, 25.)]:
        state = m.clip_value(move, 1., state)
        assert shot.speed(state[0]) == pytest.approx(speed)
    # At frame 891 the film reads 22.57, not the 22.59 of a 147-frame smooth ramp.
    h, _ = m.clip_value(sweep, (891 - 818) / 147, state)
    assert f"{shot.speed(h):.2f}" == "22.57"
    h, _ = m.clip_value(sweep, 1., state)
    assert f"{shot.speed(h):.2f}" == "20.10"
    progress = [c for (_, prop), clips in m.tracks.items()
                if prop == fb.PropertyId.MorphProgress for c in clips]
    assert progress
    for c in progress:
        assert m.labels[c.interval] == "settle"
        assert m.clip_value(c, .5, (0.,)) == pytest.approx((.5,))


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_solved_plays_and_closing_hold():
    from palladion.ir import container

    native, = suite.catalog(["tangent_native"])["shots"]
    with suite.private_build(native) as (root, script, env):
        _, keys = suite._build(native, script, root/"first", env)
        package = root/"first/scene.pldn"
        pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir)
        timing, baked = pkg.Composition().Timing(), pkg.Baked()
        spans = {(timing.Intervals(i).Label() or b"").decode():
                 (baked.Solved(i).Start(), baked.Solved(i).End())
                 for i in range(timing.IntervalsLength())}
        assert {
            "secant": (90, 144), "panel": (371, 398), "pulse-one": (399, 420),
            "half": (420, 459), "pulse-half": (459, 480), "tenth": (480, 519),
            "pulse-tenth": (519, 540), "reset": (788, 818), "sweep": (818, 965),
            "tangent": (979, 1027), "settle": (1027, 1057), "answer": (1278, 1314),
            "emphasize": (1505, 1541), "clear": (1587, 1623), "instant": (1659, 1695),
            "zeno": (1714, 1750), "direction": (1877, 1925), "erase": (2049, 2076),
            "unit-two": (2185, 2239), "close": (2239, 2400),
        }.items() <= spans.items()
        assert len(set(keys[2239:])) == 1
