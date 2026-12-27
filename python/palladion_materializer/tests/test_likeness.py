"""The picture that a mesh was made from, laid on it: a ball with a smaller one beside it, whose true colours only the picture has."""

import json

import numpy as np
import pytest

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes import likeness
from palladion_materializer.recipes.bake import covered, opened
from palladion_materializer.recipes.colour import lab
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.rays import Rays, unit
from test_recipes import FORM, ball, file, png

GROUND, SCALE, MIDDLE = (205, 208, 212), 400, np.array([330, 250])
TRUE, SHIFTED = ((170, 60, 40), (60, 110, 60)), ((205, 120, 40), (60, 80, 140))
SMALL = np.array([.24, .22, -.2])


def lines(p):
    return np.sin(150 * p[:, 1]) > .3


def coloured(two, p, lined=False, spot=None):
    """Two colours, one over the other, with lines or a dark spot (x, y, how wide) where it faces us."""
    c = np.where(p[:, 1:2] < 0, *(np.array(t, float) for t in two))
    c = c * np.where(lined & lines(p), .5, 1)[:, None]
    return c if spot is None else np.where(((np.hypot(p[:, 0] - spot[0], p[:, 1] - spot[1]) < spot[2]) & (p[:, 2] > 0))[:, None], 20, c)


@pytest.fixture(scope="module")
def solid():
    (a, f, uv), (b, g, uw) = ball(24, .3), ball(12, .1, SMALL)
    return np.concatenate([a, b]), np.concatenate([f, g + len(a)]), np.concatenate([uv * (.5, 1), uw * (.5, 1) + (.5, 0)])


def coat(solid, colour, size=512):
    """What a generator would paint on it."""
    p, f, uv = solid
    im, done = np.full((size, size, 3), 128, "u1"), np.zeros((size, size), bool)
    for part in covered(uv * size, f, size, size):
        x, y, t, b, c = part()
        im[y, x] = colour((p[f[t]] * np.stack([1 - b - c, b, c], 1)[..., None]).sum(1))
        done[y, x] = True
    likeness._rimmed(im, done)
    return im


def picture(solid, colour, lamp=None):
    """What the camera saw, 640 by 500, the middle of the cube at ``MIDDLE``. ``lamp``: x, y and how wide a white patch is mirrored."""
    y, x = np.mgrid[:500, :640] + .5
    way = unit(np.stack([(x.ravel() - MIDDLE[0]) / SCALE, (MIDDLE[1] - y.ravel()) / SCALE, np.full(x.size, -likeness.FAR)], 1))
    eye = np.array([0, 0, likeness.FAR])
    hit = Rays(solid[0], solid[1]).cast(np.broadcast_to(eye, way.shape), way)
    out, on = np.full((x.size, 3), GROUND, "u1"), hit.face >= 0
    at = eye + way[on] * hit.far[on, None]
    out[on] = colour(at) if lamp is None else np.where((np.hypot(at[:, 0] - lamp[0], at[:, 1] - lamp[1]) < lamp[2])[:, None], 255, colour(at))
    return out.reshape(500, 640, 3)


def laid_on(folder, solid, worn, seen, rough=230, metal=0):
    """The recipe's result: what it says of the picture, the colour of each triangle's middle, and where that is."""
    p, f, uv = solid
    folder.mkdir(exist_ok=True)
    matter = np.full((8, 8, 3), (0, rough, metal), "u1")
    source = file(folder / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[worn, matter], materials=[
        {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicRoughnessTexture": {"index": 1}}}])
    (folder / "seen.png").write_bytes(png(seen))
    form = {**FORM, "limits": {"triangles": 60000, "picture": 1024}}
    (folder / "job.json").write_text(json.dumps({"recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": {}}, "form": form,
                                                 "inputs": [["mesh", str(source)], ["picture", str(folder / "seen.png")]]}))
    done = recipes.run(folder)
    assert done["ok"], done
    g = Glb.read(folder / "out/thing.glb")
    im = opened(g.picture(g.doc["textures"][g.doc["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"]))
    at = (uv[f].mean(1) * im.shape[0]).astype(int)
    return done["tools"]["picture"], im[at[:, 1], at[:, 0]].astype(float), p[f].mean(1)


def off(a, b):
    return float(np.median(np.linalg.norm(lab(a / 255) - lab(b / 255), axis=1)))


def test_the_side_that_the_picture_shows_wears_it_and_the_rest_its_colours(tmp_path, solid):
    seen = picture(solid, lambda p: coloured(TRUE, p, lined=True))
    said, c, at = laid_on(tmp_path / "job", solid, coat(solid, lambda p: coloured(SHIFTED, p)), seen)
    front, back = at[:, 2] > .15, (at[:, 2] < -.1) & (np.linalg.norm(at - SMALL, axis=1) > .12) & (np.abs(at[:, 1]) > .05)
    assert said.startswith("laid on"), said
    assert off(c[front], coloured(TRUE, at[front], lined=True)) < 5 < 25 < off(coloured(SHIFTED, at[front]), coloured(TRUE, at[front]))
    light = lab(c / 255)[:, 0]
    for half in (front & (at[:, 1] < -.05), front & (at[:, 1] > .05)):
        assert np.corrcoef(light[half], lines(at[half]))[0, 1] < -.7  # its lines, too, which the generator had lost
    either = np.minimum(*(np.linalg.norm(lab(c[back] / 255) - lab(coloured(TRUE, at[back]) * k / 255), axis=1) for k in (1, .5)))
    assert np.median(either) < 14 < 25 < off(coloured(SHIFTED, at[back]), coloured(TRUE, at[back]))


def test_a_part_that_strayed_is_found_where_the_picture_has_it(solid):
    here, there = (.02, .12, .035), (.035, .115, .035)
    p, f, uv = solid
    v = likeness.View(likeness.Solid(p, f, uv[f]), coat(solid, lambda p: coloured(SHIFTED, p, spot=here), 1024))
    seen = lab(picture(solid, lambda p: coloured(TRUE, p, spot=there)) / 255)
    to, alike, led = likeness.placed(v, seen)
    lay = likeness.laid(v, seen, to, led, np.broadcast_to(lab(np.array(GROUND) / 255), (*v.shape, 3)))
    deep = np.sqrt(.3 ** 2 - .12 ** 2)
    where = lambda x, y: MIDDLE + SCALE * likeness.FAR / (likeness.FAR - deep) * np.array([x, -y])  # noqa: E731
    found = lay.at(v.pixels(np.array([[*here[:2], deep]]))[0])[0]
    assert alike > .85 and np.linalg.norm(found - where(*there[:2])) < 1 < 6 < np.linalg.norm(where(*here[:2]) - where(*there[:2]))


@pytest.mark.parametrize("rough, stays", [(20, False), (230, True)])
def test_a_lamp_that_is_mirrored_in_enamel_is_not_painted_on_it(tmp_path, solid, rough, stays):
    lamp = (.05, .12, .05)
    seen = picture(solid, lambda p: coloured(TRUE, p), lamp)
    _, c, at = laid_on(tmp_path / "job", solid, coat(solid, lambda p: coloured(SHIFTED, p)), seen, rough)
    under = (np.hypot(at[:, 0] - lamp[0], at[:, 1] - lamp[1]) < .03) & (at[:, 2] > 0)
    assert under.sum() > 5 and (off(c[under], np.full((under.sum(), 3), 255.0)) < 5) == stays
    assert stays or off(c[under], coloured(TRUE, at[under])) < 12


def test_dark_hair_behind_takes_no_hue_from_the_blue_coat_that_a_generator_paints_as_dark(tmp_path, solid):
    dark, true = ((21, 23, 30), (24, 24, 26)), ((25, 45, 115), (33, 31, 31))  # coat and hair, of which little is seen from in front
    of = lambda two, p: np.where((p[:, 1] > .05 + .4 * p[:, 2])[:, None], *(np.array(t, float) for t in two[::-1]))  # noqa: E731
    said, c, at = laid_on(tmp_path / "job", solid, coat(solid, lambda p: of(dark, p)), picture(solid, lambda p: of(true, p)))
    new, own, over = lab(c / 255), lab(of(dark, at) / 255), at[:, 1] - .05 - .4 * at[:, 2]
    behind = (at[:, 2] < -.05) & (np.linalg.norm(at - SMALL, axis=1) > .12)
    hair, cloth, front = behind & (over > .04), behind & (over < -.04), at[:, 2] > .15
    hue = np.linalg.norm(new[hair, 1:] - own[hair, 1:], axis=1)
    assert np.percentile(hue, 95) < 5 and np.median(new[cloth, 2]) < -30, (np.percentile(hue, 95), said)
    strays = lambda x: np.percentile(likeness.strayed(at[hair], own[hair], x, at[front], own[front], new[front], .6), 95)  # noqa: E731
    assert strays(new[hair]) < 4 < 15 < strays(new[hair] + (0, 8, -25))  # and it is told, where one does


def test_a_metal_keeps_its_own_light_since_the_picture_shows_the_room_that_it_mirrors(tmp_path, solid):
    tin, dark = ((200, 200, 200), (150, 150, 150)), ((70, 55, 40), (45, 35, 25))
    _, c, at = laid_on(tmp_path / "job", solid, coat(solid, lambda p: coloured(tin, p)), picture(solid, lambda p: coloured(dark, p, lined=True)), 60, 255)
    front = at[:, 2] > .15
    now, was = lab(c[front] / 255), lab(coloured(tin, at[front]) / 255)
    assert abs(np.median(now[:, 0] - was[:, 0])) < 8 and np.median(now[:, 2]) > 6
    assert np.corrcoef(now[:, 0] - was[:, 0], lines(at[front]))[0, 1] < -.3


def test_what_is_alike_on_both_sides_wears_the_picture_on_the_other_too(tmp_path):
    (a, f, uv), (b, g, uw) = ball(24, .3), ball(12, .1, (.24, .22, -.14))
    solid = np.concatenate([a, b]), np.concatenate([f, g + len(a)]), np.concatenate([uv * (.5, 1), uw * (.5, 1) + (.5, 0)])
    seen = picture(solid, lambda p: coloured(TRUE, p, lined=True))
    _, c, at = laid_on(tmp_path / "job", solid, coat(solid, lambda p: coloured(SHIFTED, p)), seen)
    aside = np.array([.14, 0, .24]) / np.hypot(.14, .24)  # it is cut in two alike halves across this
    hidden = (at[:, 2] < -.02) & ((at - 2 * (at @ aside)[:, None] * aside)[:, 2] > .2)
    light = lab(c / 255)[:, 0]
    assert all(np.corrcoef(light[k], lines(at[k]))[0, 1] < -.3 for k in (hidden & (at[:, 1] < -.05), hidden & (at[:, 1] > .05)))


def test_a_picture_of_something_else_changes_nothing(tmp_path, solid):
    worn, seen = coat(solid, lambda p: coloured(SHIFTED, p)), np.full((500, 640, 3), GROUND, "u1")
    seen[60:90, 100:560], seen[380:410, 100:560] = (30, 30, 30), (30, 30, 30)
    said, c, at = laid_on(tmp_path / "job", solid, worn, seen)
    assert said.startswith("its colours stay") and off(c, coloured(SHIFTED, at)) < 1
