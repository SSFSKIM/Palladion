"""What is placed by the box of an object that changes its shape goes along with that box, with no jump in one frame."""

import numpy as np
import pytest

import palladion as P
from palladion.rate import linear

from .golden import Evaluated
from .ink import middle


@pytest.mark.parametrize("reverse", [False, True])
def test_delayed_padding_does_not_snap_the_attachment(reverse, pld_ir, tmp_path):
    # The square that stays moves first. The one that comes out of it, or goes into it, waits till then. It is in the
    # box all the while, as Manim's copy is; what is placed by the box goes by as much as is seen of it. Neither jumps.
    one = P.VGroup(P.Square())
    two = P.VGroup(P.Square().shift(2 * P.UP), P.Square().shift(4 * P.RIGHT))
    role, target = (two, one) if reverse else (one, two)
    exact = P.Dot(key="exact").move_to(role.live.get_center())
    label = P.Dot(key="label").move_to(role.attachment.get_center())
    s = P.Scene(fps=30)
    s.add(role, exact, label)
    s.timeline = P.Sequential(P.Transform(role, target, rate_func=linear, lag_ratio=1.),
                              role.animate(rate_func=linear).shift(P.UP), P.Wait(.1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(61):
        first, later = np.clip([f / 15, f / 15 - 1], 0, 1)
        y, x = (1 - first, 2 - 2 * later) if reverse else (first, 2 * later)
        np.testing.assert_allclose(middle(ev, f, "exact"), [x, y + max(0., f / 30 - 1), 0.], atol=1e-6, err_msg=f"{f}")
        seen = later if not reverse else 1 - later
        placed = [x * seen, y if reverse else 2 * first - later, 0.] if f <= 30 else [x, y + f / 30 - 1, 0.]
        np.testing.assert_allclose(middle(ev, f, "label"), placed, atol=1e-6, err_msg=f"{f}")


@pytest.mark.parametrize("reverse", [False, True])
def test_a_selection_follows_a_member_that_retires_in_another_group(reverse, pld_ir, tmp_path):
    # `b` goes into `a`'s place and is nothing there: the label goes with it by as much as is seen of it.
    a, b, d = [P.Square().shift(x * P.RIGHT) for x in (4, 6, -4)]
    g = P.VGroup(a, b)
    selection = P.VGroup(d, b) if reverse else P.VGroup(b, d)
    label = P.Dot(key="label").move_to(selection.attachment.get_center())
    s = P.Scene(fps=10)
    s.add(g, d, label)
    s.timeline = P.Sequential(P.Transform(g, P.VGroup(P.Square().shift(4 * P.RIGHT)), rate_func=linear),
                              P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(13):
        t = min(f / 10, 1.)
        np.testing.assert_allclose(middle(ev, f, "label"), .5 * (-4. + 4. * t + (6. - 2. * t) * (1. - t)) * P.RIGHT, atol=1e-6)
