"""A live follower reads a group's box, not a frozen list of its authored parts."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.timeline.owners import OwnerRefused


def _follow(which):
    p = P.Square().shift(2 * P.LEFT)
    r = P.Circle().shift(3 * P.RIGHT)
    t = P.Triangle().shift(P.LEFT + 2 * P.UP)
    owner = P.VGroup(p, r)
    dot = P.Dot(2 * P.DOWN, key="dot")
    scene = P.Scene(fps=10)
    scene.add(owner, dot)
    if which == "always":
        dot.always.next_to(owner, P.UP)
    elif which == "nested":
        dot.next_to(P.Group(owner).live, P.UP)
    elif which == "alias":
        dot.always.next_to(P.Group(p, r), P.UP)
    else:
        dot.always.next_to(P.Group(t, r), P.UP)
    scene.timeline = P.Sequential(P.ReplacementTransform(p, t), t.animate.shift(P.UP))
    return scene


@pytest.mark.parametrize("which", ["always", "nested"])
def test_a_live_follower_cannot_keep_reading_the_original_list(which):
    with pytest.raises(NotImplementedError, match="LIVE_OWNER.*ReplacementTransform.*moving member.*fresh Group"):
        _follow(which).to_wire()


def test_reading_the_final_members_from_the_start_builds_and_follows_the_target(pld_ir):
    # Manim 0.20.1, Cairo, 10 fps: dot.add_updater(lambda d: d.next_to(owner, UP)).
    # Dot centres from the renderer immediately before drawing. The remedy
    # gives up the motion during the replacement, but not the later tracking.
    ev = Evaluated(pld_ir.exe, _follow("final"), pld_ir.tmp)
    release = {0: (0.5, 1.33), 5: (0.7834936490538901, 2.33), 10: (1.0669872981077806, 3.33),
               15: (1.0669872981077806, 3.83), 19: (1.0669872981077806, 4.318553420461303)}
    for frame, expected in release.items():
        pts = ev.points("dot", frame)
        centre = (pts.max(0)[:2] + pts.min(0)[:2]) / 2
        if frame < 10:
            assert not np.allclose(centre, expected)
            expected = release[10]
        np.testing.assert_allclose(centre, expected, atol=1e-6)


def test_a_different_list_holding_the_same_members_is_not_written_into():
    assert _follow("alias").to_wire()


def test_matching_still_requires_its_original_collection():
    p, r, t = P.Square(), P.Circle(), P.Triangle()
    owner = P.VGroup(p, r)
    scene = P.Scene(fps=10)
    scene.add(owner)
    match = P.TransformMatchingShapes(owner, P.VGroup(P.Triangle(), P.Circle()))
    scene.timeline = P.Sequential(P.ReplacementTransform(p, t), match)
    with pytest.raises(OwnerRefused, match="TransformMatchingShapes"):
        scene.to_wire()
