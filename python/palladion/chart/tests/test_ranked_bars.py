"""Cold evaluation of the actual bar and text geometry, move by move."""

from itertools import combinations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.rate import linear


def test_identity_scale_and_label_clearance_across_two_revisions(release, pld_ir, tmp_path):
    from palladion.chart import RankedBars

    revisions = ({"Hillside": 6, "Park": 3, "Lake": 1},
                 {"Lake": 7, "Park": 4, "Hill": 3, "Hillside": 2},
                 {"Park": 5, "Hillside": 4, "Lake": -2})
    chart = RankedBars(*revisions, key="counts", width=7, height=4)
    s = P.Scene(fps=30)
    s.add(chart)
    keys = list(dict.fromkeys(k for rev in revisions for k in rev))
    for k in keys:
        for part, handle in (("bar", chart.bars[k]), ("name", chart.labels[k])):
            for corner, direction in (("lo", P.DL), ("hi", P.UR)):
                s.add(P.Dot(key=f"{k}.{part}.{corner}").move_to(handle.live.get_corner(direction)))
    s.timeline = P.Sequential(chart.advance(run_time=3, rate_func=linear),
                              chart.advance(run_time=3, rate_func=linear), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)

    def box(k, part, frame):
        return np.array([ev.points(f"{k}.{part}.{side}", frame).mean(0)[:2] for side in ("lo", "hi")])

    assert chart.ticks[0] <= -2 and chart.ticks[-1] >= 7 and 0 in chart.ticks
    assert len(chart.ticks) > 2
    unit = 7 / (chart.ticks[-1] - chart.ticks[0])
    zero = -3.5 - chart.ticks[0] * unit
    for f in range(181):
        stage = min(1, f // 90)
        before, after = revisions[stage:stage+2]
        t = f / 90 - stage
        labels = {}
        for k in keys:
            bar, name = box(k, "bar", f), box(k, "name", f)
            alpha = float.fromhex(ev.node(chart.labels[k].node.key, f)["opacity"])
            assert alpha == pytest.approx(float.fromhex(ev.node(chart.bars[k].node.key, f)["opacity"]))
            assert ev.visible(chart.labels[k].node.key, f) == (alpha > 0)
            assert ev.visible(chart.bars[k].node.key, f) == (alpha > 0)
            if k in before and k in after:
                assert alpha == 1.
                value = (1-t)*before[k] + t*after[k]
                np.testing.assert_allclose(bar[:, 0], sorted([zero, zero + unit * value]), atol=1e-6)
            if alpha > 0:
                labels[k] = name
                assert name[:, 1].mean() == pytest.approx(bar[:, 1].mean(), abs=1e-5)
                assert name[1, 0] < -3.5
        if f % 90 == 0:
            assert sorted(labels, key=lambda k: -labels[k][0, 1]) == list(revisions[f // 90])
        for a, b in combinations(labels.values(), 2):
            assert np.any((a[1] < b[0]) | (b[1] < a[0])), (f, a, b)


@pytest.mark.parametrize("width", [4., 2., 1.2])
def test_tick_ink_is_distinct_and_separated_with_large_signed_values(width, release, pld_ir, tmp_path):
    from palladion.chart import RankedBars

    chart = RankedBars({"one": -2000000., "two": 8500000.}, key="orders", width=width)
    s = P.Scene(fps=10)
    s.add(chart)
    for i, label in enumerate(chart.tick_labels):
        for side, direction in (("lo", P.LEFT), ("hi", P.RIGHT)):
            s.add(P.Dot(key=f"{side}{i}").move_to(label.live.get_critical_point(direction)))
    s.timeline = P.Sequential(P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    assert len(chart.ticks) == len({label.text for label in chart.tick_labels})
    for i in range(1, len(chart.ticks)):
        left = ev.points(f"lo{i}", 0).mean(0)[0]
        right = ev.points(f"hi{i-1}", 0).mean(0)[0]
        assert left - right >= .08


def test_non_mapping_cannot_accidentally_collapse_duplicate_categories(release):
    from palladion.chart import RankedBars

    with pytest.raises(TypeError, match="mapping"):
        RankedBars([("item", 3), ("item", 4)])
