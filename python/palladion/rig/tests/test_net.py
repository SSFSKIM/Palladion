"""The net under a drawing that bends: a place on the bent drawing leads back to where it lay at rest."""

from __future__ import annotations

import numpy as np

from palladion.rig.bend import TOLERANCE, Marks
from palladion.rig.chain import Chain, outline
from palladion.rig.net import SLACK, net


def inside(shape, n, rng):
    """Places within an outline's box that it covers, by its own polygon."""
    from palladion.rig.light import covered

    p = np.asarray(shape[1], float)
    lo, hi = p.min(0), p.max(0)
    side = float((hi - lo).max())
    got = covered([shape], (*lo, *(lo + side)), (400, 400))[::-1]
    q = rng.uniform(0, 400, (40 * n, 2))
    q = q[got[q[:, 1].astype(int), q[:, 0].astype(int)] == 1]
    return lo + q[:n] / 400 * side


def test_an_arm_leads_back_to_rest_while_it_bends() -> None:
    chain = Chain([(0, 0), (0, -1.4), (0, -2.7)], across=.24)
    arm = outline(chain, .48)
    poses = chain.poses()
    n = net([arm], chain, moves=poses, margin=.02, over=lambda p: chain.place(p)[0])
    p = inside(arm, 300, np.random.default_rng(1))
    assert 60 < len(n.triangles) < 900
    for m in poses[:1] + poses[2:3]:  # not so far that it folds
        q = p + chain.weights(p) @ m
        back = n.at_rest(q, m)
        assert not np.isnan(back).any()
        off = np.linalg.norm(back + chain.weights(back) @ m - q, axis=1)  # seen where the paint is seen
        assert np.percentile(off, 95) < SLACK and off.max() < 3 * SLACK


def test_the_forearm_lies_over_the_upper_arm_it_is_folded_on() -> None:
    chain = Chain([(0, 0), (0, -1.4), (0, -2.7)], across=.24)
    arm, folded = outline(chain, .48), chain.moved([(0, 0), (0, -1.4), (.3, -.2)])
    n = net([arm], chain, moves=[*chain.poses(), folded], margin=.02, over=lambda p: chain.place(p)[0])
    p = np.array([(x, y) for x in (-.1, 0, .1) for y in (-2.0, -2.3, -2.5)])
    assert np.abs(n.at_rest(p + chain.weights(p) @ folded, folded) - p).max() < .02


def test_a_drawing_that_does_not_bend_needs_few_triangles_and_no_side_has_a_gap() -> None:
    marks = Marks({"a": (-1, 0), "b": (1, 0), "c": (0, 1), "d": (.2, -1), "e": (.3, .2)})
    t = np.linspace(0, 2 * np.pi, 41)[:-1]
    from palladion.ir import schema_fb as fb

    shape = ([fb.PathVerb.MoveTo] + [fb.PathVerb.LineTo] * 39 + [fb.PathVerb.Close], np.c_[1.3 * np.cos(t), np.sin(t)])
    still = net([shape], marks, moves=[])
    assert len(still.triangles) <= 60
    rng = np.random.default_rng(3)
    moves = rng.normal(0, .12, (5, 2))
    n = net([shape], marks, moves=[moves])
    assert len(n.triangles) > len(still.triangles)
    p = inside(shape, 400, rng)
    back = n.at_rest(marks.bent(p, moves), moves)
    assert not np.isnan(back).any() and np.linalg.norm(back - p, axis=1).max() < 3 * SLACK
    sides: dict = {}
    for tri in n.triangles:
        for i in range(3):
            sides.setdefault(tuple(sorted((int(tri[i]), int(tri[(i + 1) % 3])))), []).append(tri)
    assert max(map(len, sides.values())) == 2
    # A side with one triangle is on the rim: nothing of the drawing lies beyond it.
    rim = np.array([n.places[list(s)].mean(0) for s, ts in sides.items() if len(ts) == 1])
    assert np.all((rim[:, 0] / 1.3) ** 2 + rim[:, 1] ** 2 > .97)
    assert SLACK > TOLERANCE
