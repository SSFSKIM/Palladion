"""Light for several places of a lamp: each place shows as it was drawn, and between them one light travels."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.ir import schema_fb as fb
from palladion.rig.form import Form, Turn
from palladion.rig.light import Lights, covered, distances, lights, lit, painted, relief, step, toward, widths

V = fb.PathVerb
H, W = 200, 300
Y, X = np.mgrid[:H, :W] + .5


def disc(x, y, r):
    return np.clip(r - np.hypot(X - x, Y - y) + .5, 0, 1)


def wedge(slope=.3, at=150.0):
    """Light left of a slanted line; and the true distance to it."""
    d = (X - at - slope * (Y - H / 2)) / np.hypot(1, slope)
    return np.clip(.5 - d, 0, 1), d


def seen(l: Lights, weights, **more):
    x, y = (X[0] - 0) / 100, (H - Y[:, 0]) / 100
    return step(l.depth(np.tile(x, H), np.repeat(y, W), weights, **more)).reshape(H, W)


BOX = (0, 0, W / 100, H / 100)


def test_the_step_is_a_blurred_edge():
    v = np.linspace(-1, 1, 41)
    assert step(-1.5) > 1 - 1e-6 and step(1.5) < 1e-6 and step(0) == .5
    assert np.all(np.diff(step(v)) < 0) and np.allclose(step(v) + step(-v), 1)
    assert abs((step(-.01) - step(.01)) / .02 - 1.5) < .03  # a smooth step's own slope


def test_a_straight_border_keeps_its_distance_near_and_far():
    share, d = wedge()
    got = distances(share)
    inner = (slice(60, 140), slice(60, 240))
    off = [np.abs(got - d)[inner][np.abs(d[inner]) < within].max() for within in (6, 25, 60)]
    assert off[0] < .06 and off[1] < .2 and off[2] < 2, off  # the farther, the more the picture's own end counts


@pytest.mark.parametrize("soft", [8, 40, 90])
def test_one_place_shows_the_drawn_light_blurred_by_its_softness_without_a_ridge(soft):
    from scipy import ndimage

    thin = np.clip(5.5 - np.abs(Y - 100 - .1 * (X - 150)), 0, 1) * (np.abs(X - 150) < 90)
    share = np.maximum(thin, disc(60, 60, 30))
    got = step(distances(share, None, soft) / soft)
    assert np.abs(got - ndimage.gaussian_filter(share, .27 * soft, mode="nearest")).max() < .02


def test_between_two_places_one_border_travels_and_stays_as_wide():
    shares = [wedge(0, 90)[0], wedge(0, 210)[0]]
    l = lights(shares, BOX, softness=.02)
    for u in (0, .25, .5, .75, 1):
        row = seen(l, (1 - u, u))[100]
        assert abs(row.sum() - (90 + 120 * u)) < .5  # one edge, where it should be
        assert ((row > .02) & (row < .98)).sum() <= 5  # and never a double exposure


def test_a_border_between_opposite_lights_is_not_smeared():
    l = lights([wedge(0, 100)[0], 1 - wedge(0, 220)[0]], BOX, softness=.02)  # from the left, from the right
    at = seen(l, (.56, .44))[100]
    assert ((at > .05) & (at < .95)).sum() < 16


def test_the_kept_numbers_give_the_border_back():
    share = disc(150, 100, 60)
    l = lights([share], BOX, softness=.015)
    assert l.distance.shape == (1, 38, 54)
    assert np.abs(seen(l, (1,)) - share).max() < .2
    numbers, (low, high), most = l.numbers()
    assert numbers.dtype == np.uint16 and numbers.shape == (1, 38, 54, 2)
    assert np.abs(numbers[..., 0] / 65535 * (high - low) + low - l.distance).max() < 1e-4
    assert abs(most - .015) < 1e-9


def test_what_is_read_changes_as_its_slope_says():
    l = lights([disc(150, 100, 60)], BOX, softness=.1)
    x, y, e = np.array([.4, .9, 1.7, 2.2]), np.array([.3, 1.1, 1.4, .6]), 1e-5
    d, gx, gy, s = l.read(x, y)
    assert np.allclose((l.read(x + e, y)[0] - l.read(x - e, y)[0]) / (2 * e), gx, atol=1e-6)
    assert np.allclose((l.read(x, y + e)[0] - l.read(x, y - e)[0]) / (2 * e), gy, atol=1e-6)
    left = l.box[0]
    assert np.allclose(s, .1) and np.allclose(l.read([-5, left], [1, 1])[0][0, 0], l.read([-5, left], [1, 1])[0][0, 1])


def test_an_offset_lets_the_light_swell():
    l = lights([disc(150, 100, 50)], BOX, softness=.02)
    areas = [seen(l, (1,), offset=o).sum() for o in (0, -.1, .1)]
    assert np.allclose(np.sqrt(np.array(areas) / np.pi), [50, 60, 40], atol=1.2)


def test_under_a_line_and_past_the_part_the_light_goes_on():
    share, _ = wedge(.2)
    own = np.hypot(X - 150, Y - 100) < 70
    own &= np.abs(Y - 100) > 4  # a line of ink across it
    broken = np.where(own, share, 0)
    l = lights([broken], BOX, own=own, softness=.02)
    x0, y0, x1, y1 = l.box
    assert x0 > .6 and x1 < 2.4 and x1 - x0 < 1.8  # only the part is kept
    near = np.hypot(X - 150, Y - 100) < 66
    assert np.abs(seen(l, (1,)) - share)[near].max() < .45
    assert np.abs(seen(l, (1,)) - share)[near].mean() < .005


def test_a_painting_s_own_softness_is_found_and_shown():
    _, d = wedge(.1)
    for soft in (6, 25):
        share = step(d / soft)
        got = painted(share, np.ones((H, W), bool))
        assert np.abs(got[40:160, 130:170] / soft - 1).max() < .12
        l = lights([share], BOX)
        assert np.abs(seen(l, (1,)) - share)[20:180].max() < .05


def test_sharp_in_one_place_and_soft_in_another():
    w = widths({(.5, 1): .01, (2.5, 1): .4}, BOX, (H, W))
    assert abs(w[100, 50] - .01) < .002 and abs(w[100, 250] - .4) < .05 and w.min() > .0099
    with pytest.raises(ValueError, match="one place"):
        widths({}, BOX, (H, W))


def test_two_tones_of_a_painting():
    light, shade = np.array([.93, .6, .33]), np.array([.29, .16, .14])
    share, _ = wedge()
    picture = shade + share[..., None] * (light - shade)
    picture[90:94] = (.05, .02, .02)  # ink
    picture[:, :10] = (.1, .3, .8)  # another part
    got, own = lit((picture * 255).round().astype(np.uint8), light, shade)
    assert not own[:, :10].any() and own[20:80, 20:].all()
    assert np.abs(got - share)[own & (Y < 80)].max() < .01


def test_outlines_cover_what_they_enclose():
    k = .5523
    circle = [(1, 0), (1, k), (k, 1), (0, 1), (-k, 1), (-1, k), (-1, 0), (-1, -k), (-k, -1), (0, -1), (k, -1), (1, -k), (1, 0)]
    verbs = [V.MoveTo, *[V.CubicTo] * 4, V.Close]
    ring = [(verbs, np.array(circle) * .8 + (1.5, 1)), (verbs, np.array(circle)[::-1] * .3 + (1.5, 1))]
    got = covered(ring, BOX, (H, W))
    assert abs(got.sum() / 1e4 - np.pi * (.64 - .09)) < .002
    assert np.abs(got - disc(150, 100, 80) + disc(150, 100, 30)).max() < .12
    assert np.array_equal(covered(ring, BOX, (H, W), evenodd=True), got)
    square = [([V.MoveTo, V.LineTo, V.LineTo, V.LineTo], [(-1, .505), (1, .505), (1, 1), (-1, 1)])]  # open, and past the box
    assert abs(covered(square, BOX, (H, W)).sum() - 100 * 49.5) < 1
    assert covered([], BOX, (H, W)).sum() == 0


def test_a_part_wholly_lit_or_dark():
    l = lights([np.ones((H, W)), np.zeros((H, W))], BOX, softness=.02)
    assert seen(l, (1, 0)).min() == 1 and seen(l, (0, 1)).max() == 0


def test_what_is_refused():
    share = disc(150, 100, 50)
    with pytest.raises(ValueError, match="same rows"):
        lights([share, share[1:]], BOX)
    with pytest.raises(ValueError, match="squares"):
        lights([share], (0, 0, 1, 1))
    with pytest.raises(ValueError, match="2 softnesses for 1"):
        lights([share], BOX, softness=[1, 2])
    with pytest.raises(ValueError, match="empty"):
        lights([share], BOX, own=np.zeros((H, W), bool))
    with pytest.raises(ValueError, match="same"):
        lit(np.zeros((2, 2, 3)), (1, 0, 0), (1, 0, 0))


def normals(l: Lights, x, y):
    return -l.read(np.asarray(x, float), np.asarray(y, float))[0]


def test_a_limb_is_lit_as_a_round_bar() -> None:
    own = (np.abs(X - 150) < 40) & (Y > -1)
    l = relief(own, BOX)
    x = np.linspace(1.5 - .34, 1.5 + .34, 21)
    n = normals(l, x, np.full(21, 1.0))
    assert np.abs(n[0] - (x - 1.5) / .4).max() < .07 and np.abs(n[1]).max() < .02
    way = toward((4, 1, 0), (1.5, 1), m=np)
    assert np.allclose(way, (1, 0, 0))
    lit_ = l.depth(x, np.full(21, 1.0), way, offset=.5) < 0  # half a radius out from the middle
    assert np.abs(x[lit_].min() - 1.7) < .04 and np.all(lit_[x > 1.74])


def test_an_arm_that_turns_is_lit_from_the_lamp_s_side() -> None:
    lamp, place = (3.0, 1.0, .5), (1.0, 1.0)
    assert np.allclose(np.linalg.norm(toward(lamp, place, .7, np)), 1)
    for turn in (0, .5, np.pi / 2, 3):
        x, y, z = toward(lamp, place, turn, np)
        c, s = np.cos(turn), np.sin(turn)
        back = np.array([x * c - y * s, x * s + y * c, z])
        assert np.allclose(back, np.array([2, 0, .5]) / np.hypot(2, .5))


def test_folds_have_a_light_side_each() -> None:
    own = (np.abs(X - 150) < 90) & (np.abs(Y - 100) < 90)
    lines = own & (np.abs((X - 60) % 45) < 2)
    x, y = np.arange(.7, 2.3, .01), np.full(160, 1.0)
    turns = [np.sum(np.diff(np.sign(normals(relief(own, BOX, lines=k, creases=.6), x, y)[0])) != 0) for k in (None, lines)]
    assert turns[0] == 1 and turns[1] >= 5


def test_a_bending_part_takes_the_lamp_bone_by_bone() -> None:
    own = (np.abs(Y - 100) < 30) & (np.abs(X - 150) < 140)
    second = np.clip((X - 130) / 40, 0, 1)
    whole, bones = relief(own, BOX), relief(own, BOX, parts=[1 - second, second])
    x, y = np.linspace(.3, 2.7, 30), np.linspace(.8, 1.2, 30)
    way = toward((3, 3, 1), (1.5, 1), m=np)
    assert bones.distance.shape[0] == 6
    assert np.abs(bones.depth(x, y, (*way, *way), offset=.2, softness=1) - whole.depth(x, y, way, offset=.2, softness=1)).max() < .02
    other = (0.0, -1.0, 0.0)
    left, right = x < 1.2, x > 1.8
    got = bones.depth(x, y, (*way, *other), softness=1)
    assert np.allclose(got[left], whole.depth(x, y, way, softness=1)[left], atol=.02)
    assert np.allclose(got[right], whole.depth(x, y, other, softness=1)[right], atol=.02)


def test_a_head_that_turns_keeps_its_lamp() -> None:
    form = Form((1.5, 1.0), (.7, .9), view=(.3, 0))
    own = ((X - 150) / 70) ** 2 + ((Y - 100) / 90) ** 4 < .9
    l = relief(own, BOX, form=form)
    x, y = np.array([1.2, 1.5, 1.8]), np.array([1.2, 1.0, .7])
    d = form.slope(np.c_[x, y])
    n = np.c_[-d, np.ones(3)] / np.sqrt(1 + (d ** 2).sum(1))[:, None]
    assert np.abs(normals(l, x, y).T - n).max() < .02
    way = np.array(toward((4, 2, 1), (1.5, 1), m=np))
    assert np.allclose(form.light(way, Turn(), np), way)
    # Turned about, the light in the head's own space turns back as the head goes; its length stays.
    turned = np.array(form.light(way, Turn(.4, .1, -.2), np))
    assert np.allclose(np.linalg.norm(turned), 1)
    r = np.array(form.frame(Turn(.4, .1, -.2))[0])
    whole, rest = np.vstack([r, np.cross(*r)]), np.vstack([form._rest, np.cross(*form._rest)])
    assert np.allclose(whole @ rest.T @ turned, way)
