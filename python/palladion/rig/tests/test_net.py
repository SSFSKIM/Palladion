"""The net under a drawing that bends: a place on the bent drawing leads back to where it lay at rest."""

from __future__ import annotations

import numpy as np
import pytest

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


R, DEGREES = .22, np.pi / 180


def elbow(a: float) -> tuple:
    """An arm with a hinge, its outline, and its moves with the elbow turned by `a`."""
    chain = Chain([(0, 1), (0, 0), (0, -1)], across=R, hinges=(1,))
    c, s = np.cos(a), np.sin(a)
    return chain, outline(chain, 2 * R), chain.moved([(0, 1), (0, 0), (s, -c)])


def seen_of(arm, chain):
    """How much of the arm is at places at rest, as a figure has it for what it draws."""
    s, half = 1.0, R

    def seen(p):
        p = np.asarray(p, float).reshape(-1, 2)
        away = np.hypot(p[:, 0], p[:, 1] - np.clip(p[:, 1], -s, s))
        return np.clip((half - away) / .004 + .5, 0, 1)

    return seen


def turned(m: np.ndarray) -> np.ndarray:
    """How far each of these maps turns, in degrees."""
    return np.arctan2(m[:, 0, 1] - m[:, 1, 0], m[:, 0, 0] + m[:, 1, 1]) / DEGREES


def leaning(n, go) -> np.ndarray:
    """At each triangle's corners, how places at rest go by one of the bent drawing: the mean of what the triangles about it have that go round
    the same way, by their size at rest (`Nets::add`)."""
    was, now = n.places[n.triangles], n.bent(go)[n.triangles]
    was, now = was[:, 1:] - was[:, :1], now[:, 1:] - now[:, :1]
    size, back = np.abs(np.linalg.det(was)), (np.linalg.det(now) * np.linalg.det(was) < 0).astype(int)
    by = np.linalg.solve(now, was)
    total, much = np.zeros((len(n.places), 2, 2, 2)), np.zeros((len(n.places), 2))
    for k in range(3):
        np.add.at(total, (n.triangles[:, k], back), size[:, None, None] * by)
        np.add.at(much, (n.triangles[:, k], back), size)
    return total[n.triangles, back[:, None]] / much[n.triangles, back[:, None]][..., None, None]


@pytest.mark.parametrize("a", [60, 77, 90, 105, 125, -90])
def test_light_goes_round_an_elbow_without_facets(a) -> None:
    """The engine turns the light from corner to corner of a triangle: where the arm is seen, that is as the bend turns there, within a few degrees."""
    chain, arm, go = elbow(a * DEGREES)
    seen = seen_of(arm, chain)
    n = net([arm], chain, moves=[*chain.poses(), go], over=lambda p: chain.place(p)[0], seen=seen)
    assert len(n.triangles) < 800
    q = np.stack([v.ravel() for v in np.meshgrid(np.linspace(-.5, .5, 120), np.linspace(-.5, .5, 120))], 1)  # as a picture has it
    was, now, by = n.places[n.triangles], n.bent(go)[n.triangles], leaning(n, go)
    was, now, at = was[:, 1:] - was[:, :1], now[:, 1:] - now[:, :1], now[:, 0]
    full = np.abs(np.linalg.det(now)) > 1e-12
    was, now, at, by, first = was[full], now[full], at[full], by[full], n.places[n.triangles[full, 0]]
    u = np.einsum("qtk,tkj->qtj", q[:, None] - at, np.linalg.inv(now))
    held = (u >= 0).all(2) & (u.sum(2) <= 1)
    k = held.shape[1] - 1 - np.argmax(held[:, ::-1], 1)  # the last that holds it
    u = u[np.arange(len(q)), k]
    back = first[k] + np.einsum("qj,qjk->qk", u, was[k])
    drawn = held.any(1) & (seen(back) > .9)
    k, u, back = k[drawn], u[drawn], back[drawn]
    bend = np.eye(2) + np.einsum("qdk,ke->qde", chain.slopes(back), go)
    mean = np.einsum("qc,qcij->qij", np.c_[1 - u.sum(1), u], by[k])
    off = np.abs((-turned(mean) - turned(bend) + 180) % 360 - 180)
    assert off.mean() < .8 and np.percentile(off, 99) < 6.5


@pytest.mark.parametrize("a", [77, 90, 105, 125, -105])
def test_the_light_of_a_drawn_elbow_is_that_of_the_drawing_up_to_its_crease(a) -> None:
    """What is beyond the forearm's edge lies over nothing of the upper arm, but for a hair's breadth of it deep in the crease."""
    chain, arm, go = elbow(a * DEGREES)
    seen = seen_of(arm, chain)
    n = net([arm], chain, moves=[*chain.poses(), go], over=lambda p: chain.place(p)[0], seen=seen)
    y, x = (v.ravel() for v in np.mgrid[-.9:.9:120j, -.93 * R:.93 * R:31j])
    p = np.c_[x, y]
    back = n.at_rest(p + chain.weights(p) @ go, go)
    assert not np.isnan(back).any() and (seen(back) > .9).mean() > .996
