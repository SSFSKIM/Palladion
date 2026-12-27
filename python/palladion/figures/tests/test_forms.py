"""Garments that are a part of a figure's one skin (`forms.py`, `garments.tailored`), on small made-up figures whose skin is as machines make them: walls with an inner side,
names that are wrong for many triangles, holes."""

import numpy as np
import pytest

import palladion as P
from palladion.figures import forms, garments
from palladion.figures.tests.test_garments import plain_dancer
from palladion.three_d.even import Onto, edges_of, pieces, sewn_up

LEGS = tuple(np.array([(x, 0, .88), (x, 0, .48), (x, 0, .08)]) for x in (.09, -.09))
SKIN, SKIRT, CAPE, TASSEL = range(4)
NAMES = ["skin", "skirt", "cape", "tassel"]


def turned(rings, n=36):
    """A shut skin over rings about upright lines, given as (x, height, radius), from below to above."""
    a = 2 * np.pi * np.arange(n) / n
    return garments._tube([np.stack([x + r * np.cos(a), r * np.sin(a), np.full(n, z)], 1) for x, z, r in rings])


def body():
    limb = lambda x: turned([(x, z, r) for z, r in ((.02, .02), (.03, .045), *((z, .05) for z in np.linspace(.08, .84, 20)), (.85, .02))])  # noqa: E731
    return [limb(.09), limb(-.09), turned([(0, .8, .02), *((0, z, .13) for z in np.linspace(.81, 1.4, 14)), (0, 1.41, .05)])]


def skirt(low=.4, wide=.3, thick=.012):
    """Two walls that meet at the hem and at the waist."""
    z = np.linspace(.96, low, 16)
    r = np.interp(z, (low, .96), (wide, .135))
    n = 48
    a = 2 * np.pi * np.arange(n) / n
    ring = lambda z, r: np.stack([r * np.cos(a), r * np.sin(a), np.full(n, z)], 1)  # noqa: E731
    P = np.concatenate([*(ring(*q) for q in zip(z, r)), *(ring(*q) for q in zip(z[::-1], r[::-1] - thick))])
    i, m = np.arange(n), len(P) // n
    F = np.concatenate([np.concatenate([np.stack([n * k + i, n * ((k + 1) % m) + i, n * ((k + 1) % m) + (i + 1) % n], 1), np.stack([n * k + i, n * ((k + 1) % m) + (i + 1) % n, n * k + (i + 1) % n], 1)]) for k in range(m)])
    return P, F


def cape(thick=.01):
    """A sheet that lies on the shoulders and hangs down behind, with an inner side."""
    way = np.array([(-.05, 1.425), (.05, 1.43), (.13, 1.41), (.165, 1.3), (.18, 1.1), (.2, .8), (.22, .5)])
    s = np.linspace(0, 6, 31)
    y, z = (np.interp(s, np.arange(7), way[:, k]) for k in (0, 1))
    x = np.linspace(-.2, .2, 17)
    top = np.stack([np.tile(x, (31, 1)), np.tile(y[:, None], 17), np.tile(z[:, None], 17)], -1)
    g = np.gradient(top[:, 0, 1:], axis=0)
    out = np.stack([np.zeros(31), -g[:, 1], g[:, 0]], 1)
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    P = np.concatenate([(top + thick * out[:, None]).reshape(-1, 3), top.reshape(-1, 3)])
    i, j = (k.ravel() for k in np.meshgrid(np.arange(30), np.arange(16), indexing="ij"))
    a = 17 * i + j
    up = np.concatenate([np.stack([a, a + 1, a + 18], 1), np.stack([a, a + 18, a + 17], 1)])
    F = np.concatenate([up, up[:, ::-1] + 17 * 31])
    E, of, count = edges_of(F, len(P))
    row, col = np.nonzero(count[of[: len(up)]] == 1)
    a, b, m = up[row, col], up[row, (col + 1) % 3], 17 * 31
    return P, np.concatenate([F, np.stack([b, a, a + m], 1), np.stack([b, a + m, b + m], 1)])


def one(*meshes):
    points, faces, whose = [], [], []
    for k, (p, f) in meshes:
        faces.append(f + sum(map(len, points))), points.append(p), whose.append(np.full(len(f), k))
    return np.concatenate(points), np.concatenate(faces), np.concatenate(whose)


def mixed(whose, seed=3, how=.3):
    """Names as a machine gives them: many of a skirt's triangles are called something else."""
    dice = np.random.default_rng(seed)
    wrong = (dice.random(len(whose)) < how) & (whose == SKIRT)
    return np.where(wrong, SKIN, whose)


def levels(V, F, other=None):
    none = np.zeros(len(F), bool)
    return forms.Levels(V, sewn_up(V, F), none if other is None else other, none, LEGS, garments._tube([np.array([(.01, 0, z), (0, .01, z), (-.01, 0, z)]) for z in (.05, .06)]))


def rings(G, n):
    """How many rims a sheet has."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    E, _, count = edges_of(G, n)
    rim = np.unique(E[count == 1], return_inverse=True)[1].reshape(-1, 2)
    return connected_components(coo_matrix((np.ones(len(rim)), (rim[:, 0], rim[:, 1])), (rim.max() + 1,) * 2), directed=False)[0]


def test_a_skirt_with_two_walls_and_holes_is_one_clean_sheet():
    V, F, whose = one(*((SKIN, b) for b in body()), (SKIRT, skirt()))
    c = V[F].mean(1)
    hole = np.zeros(len(F), bool)
    hole[[np.where(whose == SKIRT, np.linalg.norm(c - at, axis=1), 9).argmin() for at in ((.24, 0, .6), (0, -.2, .75), (.05, .27, .45))]] = True
    F, whose = F[~hole], whose[~hole]
    form = forms.skirted(levels(V, F), 1.4)
    assert form.low == pytest.approx(.4, abs=.01) and form.high > .9
    leg = (whose == SKIN) & (V[F][..., 2].max(1) < .75)
    assert form.gone[(whose == SKIRT) & (V[F][..., 2].min(1) < form.high - .01)].all() and not form.gone[leg].any()
    Q, G = forms.sheet(form, V, F, form.high + .015)
    assert edges_of(G, len(Q))[2].max() == 2 and rings(G, len(Q)) == 2
    r = np.linalg.norm(Q[:, :2], axis=1)
    assert np.abs(r - np.interp(Q[:, 2], (.4, .96), (.3, .135))).max() < .008


def test_a_coat_that_is_open_a_finger_wide_in_front_is_shut():
    V, G = skirt()
    P3 = V[G].mean(1)
    slit = (np.abs(P3[:, 0] - .012) < .012) & (P3[:, 1] < 0) & (P3[:, 2] < .7)
    V, F, whose = one(*((SKIN, b) for b in body()), (SKIRT, (V, G[~slit])))
    form = forms.skirted(levels(V, F), 1.4)
    assert form.low == pytest.approx(.4, abs=.01)
    Q, T = forms.sheet(form, V, F, form.high + .015)
    assert rings(T, len(Q)) == 2 and Q[(np.abs(Q[:, 0]) < .01) & (Q[:, 1] < 0)][:, 2].min() < .42 and slit.sum() > 8


def test_two_trouser_legs_are_no_skirt():
    limb = lambda x: turned([(x, z, r) for z, r in ((.1, .02), *((z, .088) for z in np.linspace(.11, .84, 20)), (.85, .02))])  # noqa: E731
    V, F, _ = one((SKIN, limb(.09)), (SKIN, limb(-.09)), (SKIN, body()[2]))
    assert forms.skirted(levels(V, F), 1.4) is None


def flat(low, high, wide, deep, n=48):
    """A shut skin round both legs, as wide and deep as is said."""
    a = 2 * np.pi * np.arange(n) / n
    x, y = np.cos(a), np.sin(a)
    return garments._tube([np.stack([k * (np.sign(x) * (wide - deep) + deep * x), k * deep * y, np.full(n, z)], 1) for z, k in ((low, .2), (low + .005, 1), *((z, 1) for z in np.linspace(low + .02, high, 20)), (high + .005, .2))])


@pytest.mark.parametrize("seat", (.55, .62, .7))
def test_trousers_whose_legs_are_one_far_down_are_no_skirt(seat):
    limb = lambda x: turned([(x, z, r) for z, r in ((.1, .02), *((z, .088) for z in np.linspace(.11, seat + .02, 20)), (seat + .03, .02))])  # noqa: E731
    V, F, _ = one((SKIN, limb(.09)), (SKIN, limb(-.09)), (SKIN, flat(seat, .96, .178, .09)), (SKIN, body()[2]))
    assert forms.skirted(levels(V, F), 1.4) is None
    # And one over them is found where it ends, not where they part.
    V, F, _ = one((SKIN, limb(.09)), (SKIN, limb(-.09)), (SKIN, flat(seat, .96, .178, .09)), (SKIN, body()[2]), (SKIRT, skirt(low=.45, wide=.3)))
    assert forms.skirted(levels(V, F), 1.4).low == pytest.approx(.45, abs=.01)


def test_a_deep_fold_that_comes_and_goes_leaves_no_pockets():
    V, G = skirt(thick=.05)
    a = np.arctan2(V[:, 1], V[:, 0])
    z = V[:, 2]
    dent = (np.abs(a - np.pi / 2) < .1) & (z > .45) & (z < .85) & (np.round(z / .037).astype(int) % 2 == 0)
    V[dent, :2] *= .72
    V, F, _ = one(*((SKIN, b) for b in body()), (SKIRT, (V, G)))
    form = forms.skirted(levels(V, F), 1.4)
    column = form.filled[:, :, int(form.cells.of(np.array((0, 0, .5)))[2]):int(form.cells.of(np.array((0, 0, .8)))[2])]
    y = np.where(column[int(form.cells.of(np.zeros(3))[0])].any(0), column.shape[1] - 1 - column[int(form.cells.of(np.zeros(3))[0])][::-1].argmax(0), 0)
    assert np.abs(np.diff(y)).max() * forms.CELL < .025


def test_an_open_coat_ends_beside_what_it_leaves_free():
    V, F = turned([(0, z, .2) for z in np.linspace(.02, 1.0, 50)])
    F = F[np.abs(np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])[:, 2]) < 1e-9]
    c, S = V[F].mean(1), sewn_up(V, F)
    front = lambda wide: np.abs(np.arctan2(c[:, 0], -c[:, 1])) < wide  # noqa: E731
    legs = c[:, 2] < .4

    def form():
        cells = forms.Cells.about(V, forms.CELL)
        x, y = (cells.low[k] + forms.CELL * np.arange(cells.shape[k]) for k in (0, 1))
        disc = np.broadcast_to((np.hypot(x[:, None], y) < .2)[..., None], cells.shape).copy()
        return forms.Form(cells, disc, ~legs, np.zeros(cells.shape, bool), legs, ~legs, .4, .95)

    noise = np.random.default_rng(1).random(len(F)) < .2
    f = form()
    free = forms.opened(f, V, F, S, legs | (front(.6) != noise))
    assert free[~legs & front(.45)].mean() > .97 and not free[~front(.9)].any() and not (f.wall & free).any() and f.wall[~legs & ~front(.9)].all()
    k = f.cells.of(np.array([(0, -.19, .7), (0, .19, .7)]))
    assert f.body[tuple(k[0])] and not f.body[tuple(k[1])]
    for named in (legs | (c[:, 2] < .55), legs | front(.6) & (c[:, 2] > .5), legs | noise):  # a hem alone, what reaches no leg, names that are wrong
        assert not forms.opened(f := form(), V, F, S, named).any() and f.wall[~legs].all()


def test_an_arm_is_taken_out_of_what_a_skirt_meets():
    arm = turned([(.3, z, .04) for z in np.linspace(.7, 1.3, 10)])
    V, F, whose = one(*((SKIN, b) for b in body()), (SKIRT, skirt()), (SKIN, arm))
    form = forms.skirted(levels(V, F), 1.4)
    at = lambda *p: form.body[tuple(form.cells.of(np.array(p)))]  # noqa: E731
    assert at(.31, 0, 1.2)
    forms.without(form, V, np.arange(len(V)) >= len(V) - len(arm[0]))
    assert not at(.31, 0, 1.2) and at(0, 0, 1.2) and at(.09, 0, .6)


def wearer(*more, names=lambda w: w, without=None, **cloth):
    """A figure whose one skin is a body and what is given."""
    V, F, whose = one(*((SKIN, b) for b in body()), *more)
    if without is not None:
        F, whose = F[~without], whose[~without]
    whose = names(whose)

    def change(made, m):
        made.skins.meshes["figure"] = made.skins.meshes.pop("skirt")
        made.looks["figure"] = made.looks["skirt"]
        made.worn.clear()
        m.name = m.of = "figure"
        p = V[F].reshape(-1, 3)[m.weight_point]
        names = [*m.meta["groups"], "leg.L", "leg.R", "shin.L", "shin.R"]
        # Bound as such figures are, by what is nearest: a skirt's sides go with its legs.
        low = p[:, 2] < .85
        m.weight_group = np.where(low, len(names) - 4 + np.where(p[:, 0] > 0, 0, 1) + 2 * (p[:, 2] < .48), 0)
        m.meta = m.meta | {"parts": NAMES, "groups": names}
        m.part = whose

    uv = np.stack([V[F][..., 0] + .5, V[F][..., 2] / 2], -1).reshape(-1, 2)
    plain, _ = plain_dancer(P.Mesh(V[F].reshape(-1, 3), np.arange(3 * len(F)).reshape(-1, 3), uvs=uv), change)
    plain.card.data["cloth"] = {n: {"mesh": "figure", "part": n} for n in cloth or ("skirt",)}
    return plain, V, F, whose


def test_the_cloth_is_the_maker_s_outside_and_goes_with_no_leg():
    tassel = garments._tube([np.stack([.02 * np.cos(a := 2 * np.pi * np.arange(8) / 8), -.028 - np.interp(z, (.4, .96), (.3, .135)) + .008 * np.sin(a), np.full(8, z)], 1) for z in np.linspace(.62, .84, 6)])
    plain, V, F, whose = wearer((SKIRT, skirt()), (TASSEL, tassel), names=mixed)
    w = P.Figure(plain)._clothes["skirt"]
    g, K = w.cloth, plain.file.skins
    # What is drawn of it lies where the maker has it, with his picture on it.
    m = len(g.drawn_faces)
    outer = one((SKIRT, skirt()))
    on, share = Onto(outer[0], outer[1], .01)(g.drawn)
    off = np.linalg.norm((share[..., None] * outer[0][outer[1][on]]).sum(1) - g.drawn, axis=1)
    its = (g.drawn[:, 2] < .95) & (np.linalg.norm(g.drawn[:, :2], axis=1) < np.interp(g.drawn[:, 2], (.4, .96), (.3, .135)) + .02)
    assert its.sum() > .8 * len(off) and np.percentile(off[its], 99) < .006
    c = g.drawn[g.drawn_faces]
    assert m == len(g.uv) and np.percentile(np.abs(g.uv - np.stack([c[..., 0] + .5, c[..., 2] / 2], -1)), 99) < .01
    # None of the maker's skirt stays, whatever it is called, nor of what hangs over it; the legs do.
    V3 = V[F]
    under = V3[..., 2].max(1) < .9
    assert w.keep[(whose == SKIN) & (np.linalg.norm(V3.mean(1)[:, :2] - np.sign(V3.mean(1)[:, :1]) * (.09, 0), axis=1) < .06) & (V3[..., 2].max(1) < .75)].all()
    assert not w.keep[(np.linalg.norm(V3.mean(1)[:, :2], axis=1) > .16) & under].any()
    assert (np.abs(g.drawn - (0, -.24, .7)) < (.03, .01, .04)).all(1).sum() > 5
    # Held at the waist alone, by nothing that a leg leads.
    held = g.points[g.held]
    assert held[g.far == 0][:, 2].min() > .9 and held[:, 2].min() > .7
    guide = K.mesh(w.guide[0])
    legs = np.isin(np.array(guide.meta["groups"])[guide.weight_group], ["leg.L", "leg.R", "shin.L", "shin.R"])
    deep = guide.points[guide.weight_point][:, 2] < .78
    assert guide.weight[legs & deep].sum() < .02 * guide.weight[deep].sum()
    # What it meets has both legs, and is all inside it.
    A = K.mesh(w.meets[0][0])
    low = A.points[A.points[:, 2] < .7]
    assert (low[:, 0] > .05).any() and (low[:, 0] < -.05).any() and np.linalg.norm(low[:, :2], axis=1).max() < .16


def test_where_the_figure_has_no_legs_under_it_some_are_drawn():
    V, F, whose = one(*((SKIN, b) for b in body()), (SKIRT, skirt()))
    c = V[F].mean(1)
    gap = (whose == SKIN) & (c[:, 2] > .55) & (c[:, 2] < .8)
    plain, V, F, whose = wearer((SKIRT, skirt()), without=gap)
    f = P.Figure(plain)
    w = f._clothes["skirt"]
    m = plain.file.skins.mesh(w.fills)
    for x in (.09, -.09):
        at = np.linalg.norm(m.points[:, :2] - (x, 0), axis=1) < .07
        assert m.points[at][:, 2].min() < .56 and m.points[at][:, 2].max() > .75
    assert np.linalg.norm(m.points[:, :2], axis=1).max() < .16 and (np.abs(np.asarray(m.uv)[:, 1] - .345) > .05).mean() > .7  # mostly of the colour that the legs have at their ends
    assert any(s.visible and s.key != "skirt" and s.bent.skin is not None for s in f._drawn)


def test_it_is_the_same_each_time():
    a, b = (P.Figure(wearer((SKIRT, skirt()), names=mixed)[0])._clothes["skirt"] for _ in range(2))
    for k in ("points", "faces", "held", "far", "drawn", "uv", "over"):
        assert np.array_equal(getattr(a.cloth, k), getattr(b.cloth, k))


def test_a_cape_beside_a_skirt():
    plain, *_, whose = wearer((SKIRT, skirt(wide=.17)), (CAPE, cape()), skirt=1, cape=1)
    f = P.Figure(plain)
    of, skirt_ = f._clothes["cape"], f._clothes["skirt"]
    g = of.cloth
    assert len(np.unique(pieces(g.faces, edges_of(g.faces, len(g.points))[1], np.zeros(3 * len(g.faces), bool)))) == 1 and rings(g.faces, len(g.points)) == 1
    assert g.area == pytest.approx(.42 * 1.14, rel=.1)
    assert (g.points[g.held][g.far == 0][:, 2] > 1.38).all() and (g.points[:, 2] < .52).any()
    assert of.keep[whose == SKIN].mean() > .97 and not of.keep[whose == CAPE].any() and not skirt_.keep[whose == SKIRT].all()
    drawn = next(s for s in f._drawn if s.key == "figure")
    from palladion.figures.stage import _cut_out

    assert drawn.bent.mesh == _cut_out(plain.file, "figure", of.keep & skirt_.keep)


def test_a_hem_that_is_one_with_the_trousers_stays_and_is_said():
    """Wide trousers go out into thin tongues, level by level in one line with them, where the coat should end over them."""
    n = 960
    a = 2 * np.pi * np.arange(n) / n
    x, y, out = np.cos(a), np.sin(a), 1 + .6 * (np.sin(12 * a) > .6)
    ring = lambda z, k=1.0: np.stack([k * out * (np.sign(x) * .088 + .09 * x), k * out * .09 * y, np.full(n, z)], 1)  # noqa: E731
    seat = garments._tube([ring(.37, .1), *(ring(z) for z in np.linspace(.375, .425, 6)), ring(.43, .1)])
    legs = [turned([(x, z, r) for z, r in ((.1, .02), *((z, .088) for z in np.linspace(.11, .39, 12)), (.4, .02))]) for x in (.09, -.09)]
    trousers = [(SKIN, leg) for leg in legs]
    with pytest.warns(garments.GarmentWarning, match="GARMENT_NOT_CLOTH: .*'skirt'.* its hem is one with what is on the legs"):
        assert not P.Figure(wearer((SKIRT, skirt(low=.44)), (SKIN, seat), *trousers)[0])._clothes
    assert "skirt" in P.Figure(wearer((SKIRT, skirt(low=.44)), *trousers)[0])._clothes


def test_what_nothing_holds_stays_as_it_was_and_is_said():
    ring = garments._tube([np.stack([.3 + .01 * np.cos(a := 2 * np.pi * np.arange(8) / 8), .01 * np.sin(a), np.full(8, z)], 1) for z in np.linspace(.6, .8, 5)])
    plain, *_ = wearer((CAPE, ring), cape=1)
    with pytest.warns(garments.GarmentWarning, match="GARMENT_NOT_CLOTH: .*'cape'.* nothing holds it") as said:
        f = P.Figure(plain)
    assert not f._clothes and said[0].filename == __file__
    assert next(s for s in f._drawn if s.key == "figure").bent.mesh is None or f._clothes == {}
