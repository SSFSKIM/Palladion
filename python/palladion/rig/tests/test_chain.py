"""What bends along a chain of joints: it stays whole, smooth and as wide as it was, and it is a matrix times a few values."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.core import Scene, Tracker
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.bend import bendable, cubics
from palladion.rig.chain import FREE, Chain, _held, outline
from palladion.rig.tests.test_drawings import evaluated
from palladion.rig.tests.test_bend import on

ARM = [(0, 0), (1, 0), (2, 0)]
HANGING = [(0, 3), (.3, 2.05), (.4, 1.1)]


def turned(joints, *turns) -> np.ndarray:
    """The pose with each inner joint turned, and all that comes after it."""
    p = np.array(joints, dtype=float)
    for j, a in enumerate(turns, 1):
        c, s = np.cos(a), np.sin(a)
        p[j + 1:] = p[j] + (p[j + 1:] - p[j]) @ np.array([[c, s], [-s, c]])
    return p


@pytest.mark.parametrize("rest", [ARM, HANGING])
def test_at_rest_it_is_the_drawing_and_moved_whole_it_is_moved_whole(rest) -> None:
    rng = np.random.default_rng(0)
    chain = Chain(rest, round=.3, across=.2)
    p = np.array(rest)[rng.integers(0, 3, 60)] + rng.uniform(-.25, .25, (60, 2))
    w = chain.weights(p)
    assert np.allclose(w @ chain.rest, p, atol=2e-4)
    a = .8
    m = np.array([[np.cos(a), np.sin(a)], [-np.sin(a), np.cos(a)]])
    assert np.allclose(p + w @ chain.moved(chain.joints @ m + (3, -1)), p @ m + (3, -1), atol=3e-4)
    # The slopes are the weights' own, where the drawing is: at a point between two stations they change by a hair.
    e = 1e-5
    for axis, step in enumerate(np.eye(2) * e):
        slope = (chain.weights(p + step) - chain.weights(p - step)) / (2 * e)
        assert np.quantile(np.abs(slope - chain.slopes(p)[:, axis]), .99) < 2e-3


def test_a_bent_limb_keeps_its_width_and_does_not_fold() -> None:
    chain = Chain(ARM, round=.24, across=.18)
    s = np.linspace(0, 2, 201)
    r = .17
    for a in (.4, 1.0, 1.6, 2.4, -2.0):
        go = chain.moved(turned(ARM, a))
        middle, left, right = (p + chain.weights(p) @ go for p in (np.c_[s, 0 * s + d] for d in (0, r, -r)))
        outer, inner = (right, left) if a > 0 else (left, right)
        assert np.allclose(np.linalg.norm(outer - middle, axis=1), r, rtol=.002 if abs(a) < 1.7 else .02)
        assert (np.linalg.norm(inner - middle, axis=1) <= r * (1.01 if abs(a) < 1.7 else 1.03)).all()
        ways = np.diff(middle, axis=0)
        ways /= np.linalg.norm(ways, axis=1)[:, None]
        turns = np.abs(np.arctan2(ways[:-1, 0] * ways[1:, 1] - ways[:-1, 1] * ways[1:, 0], (ways[:-1] * ways[1:]).sum(1)))
        assert turns.max() < abs(a) / 6  # no corner anywhere
        # What lies on the inside goes forward, or, at a bend sharper than any elbow's drawing, back by a hair.
        back = -np.minimum((np.diff(inner, axis=0) * ways).sum(1), 0).sum()
        assert back < (.001 if abs(a) < 1.7 else .06) * r
    x = np.linspace(-1, 9, 400)
    assert np.allclose(_held(x, np)[x <= FREE], 1) and (np.diff(x * _held(x, np)) >= 0).all() and (x * _held(x, np)).max() < 1


@pytest.mark.parametrize("a", [.6, 1.2, 1.7, 2.2, -1.7])
def test_a_hinge_bends_like_an_elbow(a) -> None:
    """Within the limb's own thickness, its bones straight about it; its outside with a point, and inside the two bones lie on one another."""
    r = .14
    chain = Chain(ARM, across=r, hinges=(1,))
    assert chain.round[0] == pytest.approx(r) and Chain(ARM, across=r).round[0] >= .5
    s = np.linspace(.02, 1.98, 393)
    go, turn = chain.moved(turned(ARM, a)), np.array([[np.cos(a), np.sin(a)], [-np.sin(a), np.cos(a)]])
    middle, left, right = (p + chain.weights(p) @ go for p in (np.c_[s, 0 * s + d] for d in (0, r, -r)))
    (outer, inner), way = ((right, left), -1) if a > 0 else ((left, right), 1)
    later = lambda p: (p - (1, 0)) @ turn.T  # by the bone after it  # noqa: E731
    before, after = s <= 1 - r, s >= 1 + r
    assert np.allclose(middle[before, 1], 0, atol=1e-6) and np.allclose(later(middle[after])[:, 1], 0, atol=1e-6)
    # The outside keeps to the edges of the two bones and comes out of the round between them; no part of the limb is thinner by it.
    assert (way * outer[:, 1]).max() < r * 1.005 and (way * later(outer)[:, 1]).max() < r * 1.005
    assert np.linalg.norm(outer - middle, axis=1).min() > .995 * r
    round_one = Chain(ARM, round=r, across=r)
    p = np.array([(1.0, way * r)])
    assert np.linalg.norm(p + chain.weights(p) @ go - (1, 0)) > np.linalg.norm(p + round_one.weights(p) @ round_one.moved(turned(ARM, a)) - (1, 0)) + (.02 if abs(a) > 1 else 0) * r
    # Inside, neither half goes past the line on which they meet by more than a touch, so the edge never makes a loop.
    half = np.array([np.cos(a / 2), np.sin(a / 2)])  # across that line
    over = (inner - (1, 0)) @ half * np.where(s < 1, 1, -1)
    assert over.max() < .1 * r
    away = np.abs(s - 1) > 3 * r
    assert np.allclose(np.linalg.norm(inner - middle, axis=1)[away], r, rtol=1e-3)


def test_a_hinge_is_only_where_a_limb_is_narrow_and_nobody_says_how_round() -> None:
    assert Chain(ARM, across=.14, hinges=(1,), round=.3).hinges == () and Chain(ARM, across=.55, hinges=(1,)).hinges == ()
    a, b = Chain(ARM, across=.14, hinges=(1,), round=.3), Chain(ARM, across=.14, round=.3)
    assert np.array_equal(a.moved(turned(ARM, 1.2)), b.moved(turned(ARM, 1.2)))


@pytest.mark.parametrize("across", [0, .18])
def test_a_limb_folded_all_the_way_is_whole_round_its_joint(across) -> None:
    chain = Chain(ARM, round=.24, across=across)
    s, r = np.linspace(0, 2, 201), .17
    sides = [np.c_[s, 0 * s + d] for d in (0, r, -r)]
    left = []
    for a in (*np.linspace(165, 179, 15), 179.9, 180, 180.1, *np.linspace(181, 195, 15)):
        for spin in (0, .7):  # wherever it points: what cancels then doesn't cancel to the last bit
            c = np.array([[np.cos(spin), np.sin(spin)], [-np.sin(spin), np.cos(spin)]])
            go = chain.moved(turned(ARM, np.radians(a)) @ c)
            middle, *both = ((p + chain.weights(p) @ go) @ c.T for p in sides)
            far = [(p - middle)[100] for p in both]
            assert max(np.linalg.norm(v) for v in far) > .99 * r, a  # the elbow is there
            assert max((p[100] - (1, 0)) @ (np.cos(np.radians(a) / 2 - np.pi / 2), np.sin(np.radians(a) / 2 - np.pi / 2)) for p in both) > 0
        left.append(far[0])
    steps = np.linalg.norm(np.diff(left, axis=0), axis=1)
    assert steps.max() < .16 * r and np.linalg.norm(left[17] - left[16]) < .02 * r  # and neither side of it jumps


def test_a_bone_drawn_out_makes_the_limb_longer_and_thinner() -> None:
    chain = Chain(ARM, round=.2, volume=1)
    pose = np.array([(0, 0), (1.5, 0), (3, 0)])
    at = lambda p: np.array(p) + chain.weights(p) @ chain.moved(pose)  # noqa: E731
    assert np.allclose(at([(.5, .3), (1.5, -.3), (1, .3)]), [(.75, .2), (2.25, -.2), (1.5, .2)], atol=1e-6)


@pytest.mark.parametrize("rest", [ARM, HANGING])
def test_a_limb_is_a_smooth_closed_outline_that_bends_right(rest) -> None:
    chain = Chain(rest, round=.3, across=.17)
    verbs, points = outline(chain, (.34, .27, .2))
    [(c, closed)] = cubics(verbs, points)
    assert closed
    into, out = c[:, 3] - c[:, 2], np.roll(c, -1, 0)[:, 1] - np.roll(c, -1, 0)[:, 0]
    # Smooth all round, but for where a cap meets a side that narrows: its own angle there.
    corner = np.abs(np.arctan2(into[:, 0] * out[:, 1] - into[:, 1] * out[:, 0], (into * out).sum(1)))
    assert np.sort(corner)[:-4].max() < 1e-6 and corner.max() < .1
    b = bendable(verbs, points, chain, moves=chain.poses())
    assert b.pieces.sum() < 80
    t = np.linspace(0, 1, 21)
    for a in (.7, 2.0, -1.4):
        go = chain.moved(turned(rest, a))
        true = np.concatenate([(p := on(q[None], t)[0]) + chain.weights(p) @ go for q in cubics(b.verbs, b.points)[0][0]])
        drawn = on(cubics(b.verbs, b.bent(go))[0][0], t).reshape(-1, 2)
        assert np.linalg.norm(true - drawn, axis=1).max() < 2e-3
    stripe = outline(chain, (.34, .27, .2), a=.3, b=.8, ends=(False, True))[1]
    s, d = chain.place(stripe)
    assert d.min() > 0 and d.max() < .17
    with pytest.raises(ValueError, match="joints 0 and 1 of the chain stand on one place"):
        Chain([(1, 1), (1, 1), (2, 2)])
    with pytest.raises(ValueError, match="3 joints, not 2"):
        chain.values([(0, 0), (1, 1)])


def test_the_engine_bends_it_as_python_does(pld_ir, tmp_path) -> None:  # noqa: F811
    s = Scene(fps=10)
    s.timeline = s.beat(1)
    hand = Tracker(key="hand")
    hand.value = (2, 0)
    hand.tween("value", to=(.7, .9), during=s.timeline)
    s.add(hand)
    chain = Chain(ARM, round=.3, across=.2)
    b = bendable(*outline(chain, (.4, .3, .2)), chain, moves=chain.poses())
    s.add(b.path(chain.moves([(0, 0), (1, 0), (hand.read("value", 0), hand.read("value", 1))]), key="limb"))
    for k, f in enumerate(evaluated(s, tmp_path, pld_ir, "0:10")):
        at = np.array([float.fromhex(x) for x in f["hand"]["properties"]["value"]])
        got = np.array([float.fromhex(x) for x in f["limb"]["geometry"]["points"]]).reshape(-1, 2)
        assert np.allclose(got, b.bent(chain.moved([(0, 0), (1, 0), at])), atol=1e-6), k


def test_what_is_wide_against_its_bones_bends_over_several_of_them_at_once() -> None:
    """A fox's tail: no notch on the inside of it, where each bend by itself would be narrower than the tail."""
    tail = [(0, 0), (.5, .1), (1, 0), (1.5, -.1), (2, 0)]
    chain = Chain(tail, across=.3)
    assert (chain.round > .45).all() and len(chain.stretches) == 1
    s = np.linspace(.02, 1.98, 197)
    p, way, _, _ = chain.middle(s)
    wide = .3 * np.sin(np.pi * s / 2)[:, None] * np.c_[-way[:, 1], way[:, 0]]
    for turns in ((.4, .4, .4), (.6, .6, .5), (.5, -.5, .5)):
        for side in (1, -1):
            for flip in (1, -1):
                q = p + side * wide
                q = q + chain.weights(q) @ chain.moved(turned(tail, *(flip * a for a in turns)))
                d = np.diff(q, axis=0)
                turn = np.arctan2(d[:-1, 0] * d[1:, 1] - d[:-1, 1] * d[1:, 0], (d[:-1] * d[1:]).sum(1))
                assert np.abs(turn).max() < .25, (turns, side, flip)
    share = chain._shares(np.linspace(-.1, 2.1, 300))[0]
    assert share.min() > -1e-12 and np.allclose(share.sum(1), 1)
    uneven = Chain([(0, 0), (.2, 0), (1.5, 0), (1.7, 0), (3, 0)], across=.3)
    assert uneven._shares(np.linspace(0, 3, 300))[0].min() > -1e-12
