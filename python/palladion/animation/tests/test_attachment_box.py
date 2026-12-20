"""A fading alignment copy joins a visual attachment gradually, not in one frame."""

import numpy as np
import pytest

import palladion as P
from palladion.rate import linear

from .golden import Evaluated


@pytest.mark.parametrize("reverse", [False, True])
def test_delayed_padding_does_not_snap_the_attachment(reverse, pld_ir, tmp_path):
    # Move the persistent square first. Its new sibling fades on two
    # units away, so the exact visible box jumps at the first nonzero
    # progress. The attachment should instead approach that box.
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

    def centers(key):
        def center(f):
            p = ev.points(key, f)
            return (p.min(0) + p.max(0)) / 2
        return np.array([center(f) for f in range(61)])

    box, attached = centers("exact"), centers("label")
    np.testing.assert_allclose(attached[[0, 30, 60]], box[[0, 30, 60]], atol=1e-6)
    if reverse:
        # The delayed square shrinks towards the target's position.
        # At one third progress it is two thirds visible and still
        # two thirds of its initial distance from the leading square.
        np.testing.assert_allclose(box[20], [4/3, 0., 0.], atol=1e-6)
        np.testing.assert_allclose(attached[20], [8/9, 0., 0.], atol=1e-6)
    else:
        assert np.max(np.linalg.norm(np.diff(box, axis=0), axis=1)) > .8
    assert np.max(np.linalg.norm(np.diff(attached, axis=0), axis=1)) < .35
    np.testing.assert_allclose(attached[60] - attached[30], P.UP, atol=1e-6)


@pytest.mark.parametrize("reverse", [False, True])
def test_selected_sibling_guides_a_member_retiring_from_another_group(reverse, pld_ir, tmp_path):
    a, b, d = [P.Square().shift(x * P.RIGHT) for x in (4, 6, -4)]
    g = P.VGroup(a, b)
    selection = P.VGroup(d, b) if reverse else P.VGroup(b, d)
    label = P.Dot(key="label").move_to(selection.attachment.get_center())
    s = P.Scene(fps=10)
    s.add(g, d, label)
    s.timeline = P.Sequential(P.Transform(g, P.VGroup(P.Square().shift(4 * P.RIGHT)), rate_func=linear),
                              P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(11):
        t = f / 10
        points = ev.points("label", f)
        expected = -4. + .5 * (10. - 2. * t) * (1. - t)
        np.testing.assert_allclose((points.max(0) + points.min(0)) / 2, expected * P.RIGHT, atol=1e-6)
