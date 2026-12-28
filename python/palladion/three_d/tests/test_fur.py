"""What grows on a surface (`three_d/fur.py`): how many, where, how long, which way and in which colours."""

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError


def floor(uvs: bool = False) -> P.Mesh:
    """A square metre, up along z, its corners from 0 to 1."""
    at = np.array([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0]], float)
    return P.Mesh(at, [[0, 1, 2], [0, 2, 3]], **({"uvs": at[:, :2]} if uvs else {}))


def column(f, name: str) -> np.ndarray:
    return np.asarray(next(c for c in f.node.table.columns if c.name == name).values, float)


def grown(f) -> np.ndarray:
    k = f.node.strand
    return column(f, "place").reshape(-1, k, 3)


def test_they_stand_evenly_and_in_any_order():
    p = grown(P.Fur(floor(), 40_000, length=.1, uneven=0, messy=0))
    assert p.shape == (40_000, 4, 3) and p[:, 0, 2] == pytest.approx(0) and p[:, -1, 2] == pytest.approx(.1)
    for part in (p, p[:4_000]):  # the first of them are an even part of all
        many = np.histogram2d(part[:, 0, 0], part[:, 0, 1], bins=8)[0]
        assert many.std() / many.mean() < .15
    lit = np.histogram2d(p[:, 0, 0], p[:, 0, 1], bins=20)[0]
    assert lit.std() < .6 * np.sqrt(lit.mean())  # evener than by chance


@pytest.mark.parametrize("on, area", [(lambda: P.Sphere(radius=.1), .04 * np.pi), (lambda: P.Box(1, 1, 1), 6)])
def test_no_two_stand_together_whatever_the_triangles_are(on, area):
    """On a ball of some thousand triangles they stood in one place of each, and the skin showed between in rows."""
    p = grown(P.Fur(on(), 4_000, length=.01, uneven=0, messy=0))[:, 0]
    for part in (p, p[:400]):
        apart = np.linalg.norm(part[:, None] - part[None], axis=2)
        nearest = np.partition(apart, 1, axis=1)[:, 1]
        assert nearest.mean() > 1.1 * .5 * np.sqrt(area / len(part))  # as far as by chance, and a tenth more


def test_a_share_says_where():
    p = grown(P.Fur(floor(), 20_000, length=.01, where=lambda at: at[:, 0]))
    assert len(p) == 20_000
    many = np.histogram(p[:, 0, 0], bins=4, range=(0, 1))[0] / 20_000
    assert many == pytest.approx([1 / 16, 3 / 16, 5 / 16, 7 / 16], abs=.02)
    at = P.Fur(floor(), 2_000, length=.01, where=np.array([0, 1.0, 1.0, 0]))
    assert np.histogram(grown(at)[:, 0, 0], bins=2, range=(0, 1))[0] / 2_000 == pytest.approx([.25, .75], abs=.04)


def test_which_way_they_lie():
    p = grown(P.Fur(floor(), 500, length=1, uneven=0, messy=0, lean=60 * P.DEGREES, comb=(1, 0, 5)))
    assert p[:, -1] - p[:, 0] == pytest.approx(np.broadcast_to([np.sin(np.pi / 3), 0, .5], (500, 3)), abs=1e-5)
    bent = grown(P.Fur(floor(), 500, length=1, uneven=0, messy=0, bend=80 * P.DEGREES, comb=(1, 0, 0), points=12))
    first, last = bent[:, 1] - bent[:, 0], bent[:, -1] - bent[:, -2]
    assert first[:, 0].max() < .01 and (last[:, 0] > 4 * last[:, 2]).all()
    down = grown(P.Fur(P.Sphere(radius=1), 2_000, length=.5, droop=1, messy=0))
    assert (down[:, -1, 2] < down[:, 0, 2]).mean() > .7 and np.linalg.norm(down[:, 1:], axis=2).min() > .97


def test_tufts_and_curls():
    p = grown(P.Fur(floor(), 5_000, length=.1, clump=1, tufts=20, uneven=0, messy=0))
    assert len(np.unique(p[:, -1].round(4), axis=0)) == 20
    c = grown(P.Fur(floor(), 50, length=.1, curls=2, curl=.01, uneven=0, messy=0))
    far = np.linalg.norm(c[:, c.shape[1] // 2:, :2] - c[:, :1, :2], axis=2)
    assert .006 < far.min() and far.max() < .014


def test_colours_and_lengths_come_from_the_skin():
    red = np.zeros((4, 4, 3), np.uint8)
    red[:, :2, 0] = 255
    f = P.Fur(floor(uvs=True), 1_000, length=lambda at: .1 + .1 * at[:, 1], color=P.ImagePaint(red), uneven=0, varied=0, messy=0)
    p, k = grown(f), f.node.strand
    c = column(f, "color").reshape(-1, k, 3)[:, 0]
    assert (c[(p[:, 0, 0] > .2) & (p[:, 0, 0] < .3), 0] > .95).all() and (c[(p[:, 0, 0] > .7) & (p[:, 0, 0] < .8), 0] < .05).all()
    assert p[:, -1, 2] == pytest.approx(.1 + .1 * p[:, 0, 1], abs=1e-4)


def test_a_picture_lies_as_it_does_on_the_skin():
    stripe = np.zeros((4, 4, 3), np.uint8)
    stripe[:, :2] = 255
    said = dict(length=.01, uneven=0, varied=0, messy=0)

    def light(**how):
        f = P.Fur(floor(uvs=True), 4_000, color=P.ImagePaint(stripe, pixelated=True, **how), **said)
        p, c = grown(f)[:, 0], column(f, "color").reshape(-1, f.node.strand, 3)[:, 0, 0]
        return lambda x0, x1, up=0: c[(p[:, up] > x0) & (p[:, up] < x1)].mean()

    once, twice, slid, turned = light(), light(repeat=2), light(offset=(.5, 0)), light(angle=P.PI / 2)
    assert once(.05, .45) > .95 and once(.55, .95) < .05
    assert twice(.05, .2) > .95 and twice(.3, .45) < .05 and twice(.55, .7) > .95 and twice(.8, .95) < .05
    assert slid(.05, .45) < .05 and slid(.55, .95) > .95
    assert turned(.05, .45, 1) > .95 and turned(.55, .95, 1) < .05
    soft = P.Fur(floor(uvs=True), 4_000, color=P.ImagePaint(stripe), **said)  # its edges are its own, not those of its other side
    at, c = grown(soft)[:, 0, 0], column(soft, "color").reshape(-1, soft.node.strand, 3)[:, 0, 0]
    assert c[at < .1].min() > .99 and c[at > .9].max() < .01
    for how in (dict(offset=(P.time(), 0)), dict(width=1)):
        with pytest.raises(DiagnosticError, match="as the scene plays|flat shape"):
            light(**how)


def inwards() -> P.ParametricSurface:
    return P.ParametricSurface(lambda u, v: (P.expr.cos(u) * P.expr.sin(v), P.expr.sin(u) * P.expr.sin(v), P.expr.cos(v)), u_range=(0, P.TAU), v_range=(0, P.PI), color=P.RED)


def test_they_grow_out_of_a_solid_whichever_way_its_triangles_run():
    for skin in (P.Sphere(radius=1), inwards(), P.Group(inwards(), P.Sphere((4, 0, 0), radius=1).stretch(-1, 0))):
        f = P.Fur(skin, 2_000, length=.2, messy=0)
        p, out = grown(f), column(f, "ground").reshape(-1, f.node.strand, 3)[:, 0]
        middle = np.where(p[:, :1, 0] > 2, 4.0, 0.0) * np.array([1.0, 0, 0])
        far = np.linalg.norm(p - middle[:, None], axis=2)
        assert (np.diff(far, axis=1) > 0).all() and (out * (p[:, 0] - middle)).sum(1).min() > 0


def test_a_weight_that_undoes_the_way_up_leaves_it():
    p = grown(P.Fur(floor(), 50, length=.1, messy=0, uneven=0, lean=0, bend=0, points=4, droop=2 / 3))
    assert np.isfinite(p).all() and np.diff(p[..., 2], axis=1).min() >= 0


def test_the_same_seed_is_the_same_coat():
    a, b, c = (grown(P.Fur(floor(), 300, seed=s)) for s in (1, 1, 2))
    assert (a == b).all() and not (a == c).all()


@pytest.mark.parametrize("wrong, says", [
    (dict(many=0), "a whole number"), (dict(uneven=2), "from 0 to 1"), (dict(length=-1), "above 0"), (dict(many=3_000_000), "at most"),
    (dict(color=lambda at: at[:3]), "for 10"), (dict(length="long"), "a number"), (dict(where=lambda at: 0 * at[:, 0]), "nearly none"),
    (dict(color=P.ImagePaint(np.zeros((2, 2, 3), np.uint8))), "uvs")])
def test_what_is_refused_says_why(wrong, says):
    with pytest.raises(DiagnosticError, match=says):
        P.Fur(floor(), **{"many": 10, **wrong})
