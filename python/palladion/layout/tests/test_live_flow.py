"""Layout moves the slot; an independent offset keeps moving through its end."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.rate import linear


@pytest.mark.filterwarnings("error::UserWarning")
@pytest.mark.parametrize("grid", [False, True], ids=["flex", "grid"])
@pytest.mark.parametrize("reverse", [False, True])
def test_live_anchor_follows_the_sum_of_slot_and_shift(grid, reverse, release, pld_ir, tmp_path):
    a, b = (P.Square(side_length=1, stroke_width=0, key=k) for k in ("a", "b"))
    if grid:
        row = P.Grid(a, b, columns=2, column_gap=.4)
        spread = row.animate(run_time=1, rate_func=linear).layout(column_gap=1.4)
    else:
        row = P.Flex(a, b, gap=.4)
        spread = row.animate(run_time=1, rate_func=linear).layout(gap=1.4)
    tag = P.Square(side_length=.2, stroke_width=0, key="tag")
    tag.always.next_to(a, P.UP, buff=.2)
    shift = a.animate(run_time=2, rate_func=linear).shift(.4 * P.RIGHT)
    motion = P.Parallel(shift, spread) if reverse else P.Parallel(spread, shift)
    scene = P.Scene(fps=10)
    scene.add(row, tag)
    scene.timeline = P.Sequential(P.Wait(.2), motion, P.Wait(.2))

    ev = _run(scene, tmp_path, pld_ir)
    assert ev.spans["Parallel"] == (2, 22)
    for f in range(25):
        t = max(0, (f - 2) / 10)
        # Two unit squares straddle the gap. Only the first has an
        # offset: it reverses direction just as the slots stop moving.
        slot = .7 + .5 * min(t, 1)
        x = -slot + .2 * min(t, 2)
        centers = [ev.points(k, f).mean(axis=0)[:2] for k in ("a", "b", "tag")]
        np.testing.assert_allclose(centers, [[x, 0], [slot, 0], [x, .8]], atol=1e-6)
