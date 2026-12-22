"""S02_ToTheGraph: geometry and zero-based observations of the 1080p30 movie."""
import json
import subprocess

import numpy as np
import pytest
from palladion.mobject import RecordedBoxes, using_measure_provider

from perf.c11 import suite


def test_tangent_stays_centered_on_the_trip_and_parallel_at_both_contacts():
    from perf.c11.library.mvt.native import scene

    with using_measure_provider(RecordedBoxes(default=(-.3, -.35, .3, .35))):
        axes = scene.trip_axes()
        for hour, miles, mph in [
            (.13, 1.96825, 25.6), (.25, 7, 60), (.50, 30, 110.3),
            (.75, 53, 60), (.95, 59.47214, 12.2),
        ]:
            line = scene.tangent(axes, hour)
            a, b = [np.array(axes.point_to_coords(point), float)[:2]
                    for point in (line.get_start(), line.get_end())]
            assert (a+b)/2 == pytest.approx((hour, miles), abs=1e-5)
            assert round((b[1]-a[1])/(b[0]-a[0]), 1) == mph
            assert b[0]-a[0] == pytest.approx(.2255 if hour == .13 else .30)


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_movie_plays_speedometer_and_holds():
    from palladion.ir import container, schema_fb as fb

    shot, = suite.catalog(["mvt_native"])["shots"]
    with suite.private_build(shot) as (root, script, env):
        _, keys = suite._build(shot, script, root/"first", env)
        package = root/"first/scene.pldn"
        pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir)
        comp, baked = pkg.Composition(), pkg.Baked()
        timing = comp.Timing()
        spans = {(timing.Intervals(i).Label() or b"").decode():
                 (baked.Solved(i).Start(), baked.Solved(i).End())
                 for i in range(timing.IntervalsLength())}
        assert {
            "axes": (0, 102), "curve": (209, 400), "secant": (400, 530),
            "rise-run": (530, 650), "quotient": (650, 660), "pulse": (660, 930),
            "caption": (930, 1090), "pen": (1119, 1134), "slope": (1134, 1260),
            "speedometer": (1260, 1361), "traffic": (1531, 1561), "first": (1561, 1654),
            "flash-one": (1654, 1681), "open-road": (1681, 1861), "second": (1861, 1960),
            "flash-two": (1960, 1987), "finish": (1987, 2038), "clear": (2038, 2071),
            "handoff": (2071, 2115),
        }.items() <= spans.items()
        for start, end in [(102, 209), (1090, 1119), (1361, 1531), (2071, 2115)]:
            assert len(set(keys[start:end])) == 1
        # Read the number's own value, not a second derivative of the tracker.
        # Rounding the travel spans to the play lengths changes the in-between digits.
        mph = next(str(comp.Nodes(i).Id()) for i in range(comp.NodesLength())
                   if comp.Nodes(i).Key() == b"mph")
        for frame, speed in {
            1531: 25.6, 1546: 33.3, 1560: 41.4, 1561: 41.5, 1600: 49.1, 1653: 59.8,
            1654: 60, 1681: 60, 1771: 104.9, 1861: 100.7, 1910: 82.9, 1959: 60.1,
            1960: 60, 1987: 60, 2012: 30.5, 2037: 12.2,
        }.items():
            data = subprocess.check_output([suite.IR, "evaluate", package, "--frames",
                                            f"{frame}:{frame+1}"], env=env)
            value = json.loads(data)["nodes"][mph]["properties"]["value"][0]
            assert round(float.fromhex(value), 1) == speed, frame
