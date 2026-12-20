"""A second panel has its own phase. Its displacement cannot hide a shared read."""

from copy import deepcopy

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.chart import LineChart, PieChart, RankedBars, ScatterPlot


@pytest.mark.parametrize("cls,field,first,last", [
    (LineChart, "lines", [(0, 1), (2, 3)], [(0, 4), (2, 0)]),
    (PieChart, "slices", 2, 3),
    (RankedBars, "bars", 1, 4),
    (ScatterPlot, "markers", (1, 3), (4, 0)),
])
def test_copy_keeps_its_own_motion_and_visibility(cls, field, first, last, release, pld_ir, tmp_path):
    original = cls({"A": first, "B": first}, {"A": last}, key="panel")
    twin = deepcopy(original)
    offset = np.array([3., 1., 0.])
    twin.shift(offset)  # also rewrites expression path points
    scene = P.Scene(fps=30)
    scene.add(original, twin)
    for name, chart in (("original", original), ("twin", twin)):
        mark = getattr(chart, field)["A"]
        mark.node.key = name
        chart.labels["B"].node.key = name + ".exit"
        scene.add(P.Dot(chart.labels["A"].live.get_center(), key=name + ".label"))
    scene.timeline = P.Sequential(twin.advance(), original.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    assert ev.visible("original.exit", 30)
    assert not ev.visible("twin.exit", 30)
    assert not np.allclose(ev.points("original", 0), ev.points("original", 60))
    for f in range(31):
        for part in ("", ".label"):
            np.testing.assert_allclose(ev.points("twin" + part, f) - offset,
                                       ev.points("original" + part, f + 30), atol=1e-6)


def test_leader_never_points_at_the_other_badge(release, pld_ir, tmp_path):
    chart = ScatterPlot({"A": (0, 1), "B": (4, 3)}, {"A": (0, 3), "B": (4, 1)}, key="change")
    scene = P.Scene(fps=30)
    scene.add(chart)
    scene.timeline = P.Sequential(chart.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for f in range(31):
        for k in ("A", "B"):
            leader = "change.leader." + k
            if ev.visible(leader, f) and float.fromhex(ev.node(leader, f)["opacity"]) > .001:
                badge = ev.points("change.badge." + k, f).mean(0)
                end = ev.points(leader, f)[-1]
                assert np.linalg.norm(end - badge) < .12, (k, f)


def test_copy_after_play_starts_at_the_displayed_observation(release, pld_ir, tmp_path):
    scene = P.Scene(fps=30)
    chart = ScatterPlot({"A": (0, 0)}, {"A": (1, 2)}, {"A": (1, 4)}, key="original")
    scene.add(chart)
    scene.play(chart.advance())
    twin = chart.copy()
    twin.markers["A"].node.key = "copy"
    scene.play(P.Add(twin))
    scene.play(twin.advance())
    scene.wait(.2)
    ev = _run(scene, tmp_path, pld_ir)
    baseline = ev.points("original.mark.A", 30)
    np.testing.assert_allclose(ev.points("copy", 30), baseline, atol=1e-6)
    np.testing.assert_allclose(ev.points("original.mark.A", 60), baseline, atol=1e-6)
    np.testing.assert_allclose(ev.points("copy", 60), baseline + (0, 2.5, 0), atol=1e-6)
