"""What the rig arithmetic promises, checked against formulas: `python3 perf/tools/rigs/test_rigmath.py`."""
import math

import numpy as np
from shapely.geometry import LineString, Polygon
from shapely.ops import unary_union

import rigmath as R

rng = np.random.default_rng(7)


def test_two_bones():
    for _ in range(3000):
        l1, l2 = rng.uniform(.3, 2, 2)
        root, t = rng.uniform(-3, 3, (2, 2))
        side = rng.choice([-1, 1])
        a, m, e = R.two_bones(root, t, l1, l2, side)
        assert abs(math.dist(a, m) - l1) < 1e-9 and abs(math.dist(m, e) - l2) < 1e-9
        d = math.dist(root, t)
        if abs(l1 - l2) < d < .94 * (l1 + l2):
            assert math.dist(e, t) < 1e-9
        cross = (e - a)[0] * (m - a)[1] - (e - a)[1] * (m - a)[0]
        assert cross * side > -1e-6
        assert math.dist(R.two_bones(root, t, l1, l2, side, stretch=1)[2], t) < 1e-9 or d < abs(l1 - l2)
    # no snap: the elbow's angle has a bounded speed as the hand is pulled past the arm's reach
    ang = []
    for d in np.linspace(1.5, 2.5, 2001):
        a, m, e = R.two_bones((0, 0), (d, 0), 1, 1)
        ang.append(math.atan2(m[1], m[0]))
    assert np.abs(np.diff(ang)).max() / (1 / 2000) < 4


def test_spine_rest_and_ends():
    J = [(0, 0), (1, .3), (2.2, 0), (3, .8)]
    sp = R.Spine(J, round=.3)
    P = np.stack([rng.uniform(-.2, 3.2, 400), rng.uniform(-.4, .9, 400)], -1)
    s, d = sp.place(P)
    assert np.abs(sp.at(s, d) - P).max() < 1e-6  # at rest, nothing moves
    p, *_ = sp.frame(np.array([0, sp.length]))
    assert np.abs(p - np.array([J[0], J[-1]])).max() < 1e-12
    s = np.linspace(0, sp.length, 20001)
    p, t, m, k = sp.frame(s)
    v = np.gradient(p, s, axis=0)
    assert np.abs(v - t * m[:, None])[2:-2].max() < 1e-3 and np.abs(np.diff(k)).max() < .02  # smooth, curvature too


def test_limb_at_any_bend():
    """Against the union of discs along the same curve: never thinner, never split, no hole."""
    r = .22
    worst = 0
    for deg in range(0, 176, 25):
        for h in (.15, .22, .5):
            J = R.chain((0, 0), 0, [1, 1], [math.radians(deg)])
            sp = R.Spine(J, round=h)
            ring = sp.band(r)
            # the non-zero fill: every small quad between neighbours wound the same way
            n = 1000  # enough to follow a limb folded back on itself
            s = np.linspace(0, sp.length, n)
            up, dn = sp.at(s, r), sp.at(s, -r)
            q = np.stack([dn[:-1], dn[1:], up[1:], up[:-1]], 1)
            area = .5 * (q[..., 0] * np.roll(q[..., 1], -1, 1) - np.roll(q[..., 0], -1, 1) * q[..., 1]).sum(1)
            assert area.min() > -1e-9, (deg, h, area.min())
            fill = unary_union([Polygon(x).buffer(0) for x in q])
            assert fill.geom_type == "Polygon"
            centre = sp.frame(np.linspace(0, sp.length, 400))[0]
            swept = LineString(centre).buffer(r, quad_segs=32, cap_style="flat")
            worst = max(worst, swept.difference(fill.buffer(.004)).area / swept.area)
            holes = sum(Polygon(i).area for i in fill.interiors)
            assert holes < 1e-3, (deg, h, holes)
            assert len(ring) > 100
    print(f"limb: at most {100 * worst:.2f}% of the swept discs uncovered")
    assert worst < .001


def test_spring():
    for z in (.2, .7, 1, 1.6):
        x = v = 0.0
        y = w = 0.0
        for _ in range(60):
            x, v = R.spring_step(x, v, 1, 1, 1 / 30, 1.7, z)
        for _ in range(6000):
            y, w = R.spring_step(y, w, 1, 1, 1 / 3000, 1.7, z)
        assert abs(x - y) < 1e-8 and abs(v - w) < 1e-6  # the step's length does not matter
    # against small explicit steps, for a moving target
    f, z = 2.0, .3
    x = v = y = w = 0.0
    k, c, h = (2 * math.pi * f) ** 2, 4 * math.pi * f * z, 1e-5
    x, v = R.spring_step(0, 0, 0, .5, .1, f, z)
    for i in range(10000):
        a = k * ((i + .5) * h * 5 - y) - c * w
        w += a * h
        y += w * h
    assert abs(x - y) < 1e-3


def test_chain_settles_and_keeps_lengths():
    c = R.LooseChain([.4, .4, .3], [0, .3, .3], damping=.3)
    a = c((0, 0), 0, 1 / 60)
    for i in range(1200):
        x = math.sin(i / 12) if i < 200 else 0
        P = c((x, 0), 0, 1 / 60)
        assert np.abs(np.hypot(*np.diff(P, axis=0).T) - [.4, .4, .3]).max() < 1e-9
    assert np.abs(P - a).max() < 1e-3


def test_curl_and_keys():
    P = R.curl((0, 0), (1, .7), [.5, .4, .4, .3, .2])
    assert math.dist(P[-1], (1, .7)) < 1e-9
    w = R.between(.4, [0, .5, 1])
    assert abs(w.sum() - 1) < 1e-12 and np.allclose(R.between(.5, [0, .5, 1]), [0, 1, 0])


def test_walk_plants_its_feet():
    for D in (.5, 1, 3.7, -4.2, 9):
        w = R.Walk(D)
        Q = np.linspace(0, w.end, 6001)
        for side in (0, 1):
            a, pitch = zip(*[w.foot(side, q) for q in Q])
            a, pitch = np.stack(a), np.array(pitch)
            way = 1 if D > 0 else -1
            p = pitch * way
            sole = lambda x: a + np.stack([way * (x * np.cos(p) + w.ankle * np.sin(p)), x * np.sin(p) - w.ankle * np.cos(p)], -1)
            heel, ball = sole(-w.heel), sole(w.ball)
            low = np.minimum(heel[:, 1], ball[:, 1])
            assert low.min() > -1e-9, (D, side, low.min())
            assert np.abs(np.diff(a, axis=0)).max() < .02 * max(1, abs(w.S)), (D, side)  # no jump
            for part in (heel, ball):  # what touches the ground does not slide
                on = (part[:-1, 1] < 1e-9) & (part[1:, 1] < 1e-9)
                assert np.abs(np.diff(part[:, 0]))[on].max(initial=0) < 1e-9, (D, side)
            assert abs(a[0, 0]) < 1e-9 and abs(a[-1, 0] - D) < 1e-9
        L = 1.4
        knees = []
        for q in Q[::4]:
            hip = np.array([w.body(q), w.hips(q, L)])
            for side in (0, 1):
                j = R.two_bones(hip, w.foot(side, q)[0], L / 2, L / 2, soft=.012, stretch=1)
                k = np.abs(np.diff(np.unwrap(np.arctan2(*np.diff(j, axis=0).T[::-1]))))[0]
                assert math.dist(hip, w.foot(side, q)[0]) < .99 * L
                knees.append(k)
        k = np.array(knees).reshape(-1, 2)
        assert np.degrees(np.abs(np.diff(k, axis=0))).max() < 1.6 * max(1, abs(w.S) / .9) * (Q[4] / .0065), D  # no pop
        b = np.array([w.body(q) for q in Q])
        assert abs(b[-1] - D) < 1e-9 and np.diff(b, 2).max() < 1e-4


def test_turning_head():
    pts = rng.uniform(-.25, .25, (6, 2))
    sp = R.on_globe(pts, (0, 0), (.4, .45))
    views = {0: pts, .8: R.seen(sp, .8)[:, :2] + rng.uniform(-.03, .03, (6, 2)), 1.5: rng.uniform(-.3, .4, (6, 2))}
    for k, v in views.items():
        assert np.abs(R.turned(sp, k, views) - v).max() < 1e-12  # each drawing is met exactly
    path = np.stack([R.turned(sp, y, views) for y in np.linspace(0, 1.5, 301)])
    assert np.abs(np.diff(path, axis=0)).max() < .02 and np.abs(np.diff(path, 2, axis=0)).max() < .001  # no jump
    assert np.abs(R.turned(sp, .4, {}) - R.globe(pts, (0, 0), (.4, .45), .4)[0]).max() < 1e-12


def test_lamp_keys_and_exposures():
    keys = [0.3, 2.0, 4.1]
    for i, k in enumerate(keys):
        assert np.allclose(R.around(k + 2 * math.pi, keys), np.eye(3)[i])
    W = np.stack([R.around(a, keys) for a in np.linspace(0, 2 * math.pi, 721)])
    assert np.abs(W.sum(1) - 1).max() < 1e-12 and np.abs(W[0] - W[-1]).max() < 1e-12 and np.abs(np.diff(W, axis=0)).max() < .01
    e = R.Exposures([(0, 2), (1, 3), (1.25, 1)], 24)  # twos, a hold of three, then ones
    shown = [round(e(f / 24) * 24) for f in range(33)]
    assert shown[:4] == [0, 0, 2, 2] and shown[24:33] == [24, 24, 24, 27, 27, 27, 30, 31, 32]


def test_marks():
    rest, pts = rng.uniform(-1, 1, (12, 2)), rng.uniform(-1.2, 1.2, (300, 2))
    W = R.Marks(rest, loose=0).weights(pts)
    assert np.abs(W.sum(1) - 1).max() < 1e-9 and np.abs(W @ rest - pts).max() < 1e-9  # at rest nothing moves
    turn = R.turn(rest, .7) * 1.3 + [2, 1]
    assert np.abs(W @ turn - (R.turn(pts, .7) * 1.3 + [2, 1])).max() < 1e-9  # a move, a turn, a size stay one
    put = rest + rng.uniform(-.1, .1, (12, 2))
    assert np.abs(R.Marks(rest, loose=0).weights(rest) @ put - put).max() < 1e-9  # each mark arrives


if __name__ == "__main__":
    for name, f in list(globals().items()):
        if name.startswith("test_"):
            f()
            print("ok", name)
