"""The picture that a mesh was made from, laid on it: a ball with a smaller one beside it, whose true colours only the picture has."""

import io
import json
import tracemalloc

import numpy as np
import pytest
from PIL import Image

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes import light, likeness
from palladion_materializer.recipes.bake import covered, opened
from palladion_materializer.recipes.colour import lab, linear, table
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.rays import Rays, unit
from test_recipes import FORM, ball, box, file, joined, png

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


def laid_on(folder, solid, worn, seen, rough=230, metal=0, unlit=None):
    """The recipe's result: what it says of the picture, the colour of each triangle's middle, and where that is."""
    p, f, uv = solid
    folder.mkdir(exist_ok=True)
    matter = np.full((8, 8, 3), (0, rough, metal), "u1")
    source = file(folder / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[worn, matter], materials=[
        {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicRoughnessTexture": {"index": 1}}}])
    (folder / "seen.png").write_bytes(png(seen))
    inputs = [["mesh", str(source)], ["picture", str(folder / "seen.png")]]
    if unlit is not None:
        (folder / "unlit.png").write_bytes(png(unlit))
        inputs.append(["unlit", str(folder / "unlit.png")])
    form = {**FORM, "limits": {"triangles": 60000, "picture": 1024}}
    (folder / "job.json").write_text(json.dumps({"recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": {}}, "form": form,
                                                 "inputs": inputs}))
    done = recipes.run(folder)
    assert done["ok"], done
    assert "couldn't" not in done["tools"]["picture"], done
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


def test_the_light_of_a_picture_goes_and_what_is_coloured_stays(tmp_path, solid):
    """A picture without light is right about where light lies, and wrong about how light a thing is and about an eye that shines."""
    eye, middle = (.05, .1, .05), .75
    at_eye = lambda p, wide: (np.hypot(p[:, 0] - eye[0], p[:, 1] - eye[1]) < wide) & (p[:, 2] > 0)  # noqa: E731
    lit = picture(solid, lambda p: np.where(at_eye(p, eye[2])[:, None], (40, 70, 170), coloured(TRUE, p) * np.clip(middle + 1.6 * p[:, :1], .4, 1.3)))
    dark = picture(solid, lambda p: coloured(TRUE, p, spot=eye) * .5)
    worn = coat(solid, lambda p: coloured(SHIFTED, p))
    (as_lit, was, at), (said, c, _), (other, kept, _) = (laid_on(tmp_path / str(i), solid, worn, lit, unlit=u) for i, u in enumerate((None, dark, dark[:, ::-1])))
    front = (at[:, 2] > .15) & (np.abs(at[:, 1]) > .05) & ~at_eye(at, .09)
    true = coloured(TRUE, at) * middle
    slope = lambda x: abs(np.polyfit(at[front, 0], (lab(x / 255) - lab(true / 255))[front, 0], 1)[0])  # noqa: E731
    assert slope(c) < .1 * slope(was) and off(c[front], true[front]) < 4 and "taken out of the picture" in said, said
    iris = at_eye(at, .03)
    assert iris.sum() > 5 and np.median(lab(c[iris] / 255)[:, 2]) < -25
    assert "shows something else" in other and (kept == was).all() and "light" not in as_lit


def test_a_ground_that_says_nothing_of_the_light_is_taken_for_white(monkeypatch):
    y, x = np.mgrid[:60, :80] / 60
    own = np.stack([.5 + .2 * np.sin(9 * x), .3 + .1 * y, .2 + 0 * x], -1)
    seen, its, smooth = own * (.5 + .4 * x[..., None]), np.ones(x.shape, bool), np.zeros(x.shape)
    iris = (x - .7) ** 2 + (y - .5) ** 2 < .02
    own[iris], seen[iris] = .15, (.3, .4, .8)  # a colour that is to come back
    seen = lab(seen)
    of = lambda *ground: light.out_of(seen, lab(own), its, smooth, lab(np.array(ground, float)))  # noqa: E731
    for dark in ((0, 0, 0), (0, .02, .1), (0, .2, .9)):
        assert np.abs(of(*dark) - of(.8, .8, .8)).max() < 1e-6
    assert np.abs(of(.85, .8, .7) - of(.8, .8, .8)).max() > .01  # a lamp's own hue counts
    assert (light.out_of(seen, lab(own), its, smooth, np.full(3, np.nan)) == seen).all() and light.same(seen, seen, ~its) == 0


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


@pytest.mark.parametrize("spot", [None, (0, .1, .06)])
def test_a_grey_thing_on_grey_ground_stays_grey_where_it_is_hidden(tmp_path, solid, spot):
    pale, true = ((180, 184, 176), (232, 235, 228)), ((188, 191, 195), (226, 229, 233))
    (p, f, uv), behind = solid, lambda p: (p[:, 2:] < -.05) & (np.abs(p[:, 1:2]) < .12)  # there the generator has it as the ground is
    g = meshed(tmp_path, solid, coat(solid, lambda p: np.where(behind(p), GROUND, coloured(pale, p, spot=spot))))
    said, at = likeness.over(g, png(picture(solid, lambda p: coloured(true, p, spot=spot))))["picture"], p[f].mean(1)
    c = opened(g.picture(0))[tuple((uv[f].mean(1) * 512).astype(int).T[::-1])].astype(float)
    front, light = (at[:, 2] > .2) & (np.abs(at[:, 1]) > .03) & (np.hypot(at[:, 0], at[:, 1] - .1) > .08), lab(c / 255)[:, 0]
    assert said.startswith("laid on") and off(c[front], coloured(true, at[front])) < 2
    assert light[behind(at)[:, 0]].min() > 70, said


def test_what_is_seen_says_less_of_a_hidden_place_the_further_that_is():
    x, z = (v.ravel() for v in np.meshgrid(np.linspace(-.5, .5, 201), np.linspace(-.05, .05, 21)))
    i = (np.arange(20)[:, None] * 201 + np.arange(200)).ravel()
    s = likeness.Solid(np.stack([x, 0 * x, z], 1), f := np.concatenate([np.stack([i, i + 1, i + 202], 1), np.stack([i, i + 202, i + 201], 1)]), np.zeros((len(f), 3, 2)))
    red, seen, ground = np.full((4, 4, 3), (150, 60, 50), "u1"), x < -.35, np.array([90, 0, 0])
    skin = likeness.skin_of(s, red, table(np.zeros((1, 3)), np.ones(1), np.zeros((1, 3))))
    at, was = skin.points[skin.points[:, 0] < -.35], skin.colour[0]
    now = np.broadcast_to(was + (0, -20, 20), at.shape)
    moved = np.linalg.norm(likeness.led_on(skin, at, np.broadcast_to(was, at.shape), now, ground, (at, now)), axis=1)
    x = skin.points[:, 0]
    assert moved[x < .1].min() > 27 and moved[x > .49].max() < 6
    along = np.array([moved[np.abs(x - k) < 1e-6].mean() for k in np.linspace(-.5, .5, 201)])
    assert np.abs(np.diff(along)).max() < 1  # and no border shows


# --- a mesh that isn't understood keeps its colours -------------------------------------------------------------------------------


def meshed(folder, solid, worn, materials=None, more=None):
    p, f, uv = solid
    pbr = {"baseColorTexture": {"index": 0}, "metallicFactor": 0}
    return Glb.read(file(folder / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[worn], more=more,
                         materials=materials or [{"pbrMetallicRoughness": pbr}]))


def why_kept(g, seen):
    """What it says where it leaves a mesh as it is, and that it does so knowingly."""
    was = g.bytes()
    said = likeness.over(g, png(seen))["picture"]
    assert g.bytes() == was and said.startswith("its colours stay: ") and "couldn't" not in said, said
    return said.removeprefix("its colours stay: ")


@pytest.fixture(scope="module")
def worn(solid):
    return coat(solid, lambda p: coloured(SHIFTED, p))


@pytest.fixture(scope="module")
def seen(solid):
    return picture(solid, lambda p: coloured(TRUE, p))


def laid_out(p, f):
    """Each triangle in a square of its own of the picture."""
    n = int(np.ceil(np.sqrt(len(f))))
    corner = np.stack(np.divmod(np.arange(len(f)), n)[::-1], 1)[:, None] + [[.1, .1], [.9, .1], [.1, .9]]
    return p[f].reshape(-1, 3), np.arange(3 * len(f)).reshape(-1, 3), corner.reshape(-1, 2) / n


def test_what_is_hardly_seen_or_only_from_aside_keeps_its_colours(tmp_path):
    plain = lambda p: coloured(TRUE, p)  # noqa: E731
    wire = laid_out(*joined(*(box((x, -.4, -.0001), (x + .0002, .4, .0001)) for x in np.linspace(-.3, .3, 4))))
    assert "hardly anything" in why_kept(meshed(tmp_path, wire, coat(wire, plain)), picture(wire, plain))
    tilted = np.array([[x, y, 5 * y] for y in (-.09, .09) for x in (-.4, .4)]), np.array([[0, 1, 3], [0, 3, 2]])
    aside = laid_out(*tilted)
    assert "seen well enough" in why_kept(meshed(tmp_path, aside, coat(aside, plain)), picture(aside, plain))


def test_a_mesh_of_another_size_or_place_keeps_its_colours_and_what_no_triangle_has_is_not_looked_at(tmp_path, solid, worn, seen):
    p, f, uv = solid
    of = lambda q: (q, f, uv)  # noqa: E731
    near = p + [0, 0, likeness.FAR - .3001]
    for q in (p * 100, p / 100, p + [0, 3, 0], near):
        assert "size and place" in why_kept(meshed(tmp_path, of(q), worn), seen)
    lone = np.concatenate([p, [[90, 0, likeness.FAR - 1e-9]]]), f, np.concatenate([uv, [[7, 7]]])
    got, *_ = likeness._plain(meshed(tmp_path, lone, worn))
    assert np.allclose(got.points, p, atol=1e-6) and likeness.View(got, worn).shape == likeness.View(likeness.Solid(p, f, uv[f]), worn).shape


@pytest.mark.parametrize("more", [{"alphaMode": "MASK"}, {"alphaMode": "BLEND"}, {"extensions": {"KHR_materials_transmission": {"transmissionFactor": 1}}}])
def test_what_something_shows_through_keeps_its_colours(tmp_path, solid, worn, seen, more):
    pbr = {"baseColorTexture": {"index": 0}}
    assert "shows through" in why_kept(meshed(tmp_path, solid, worn, [{"pbrMetallicRoughness": pbr, **more}]), seen)


def test_a_picture_of_colours_that_also_glows_stays(tmp_path, solid, worn, seen):
    def again(g):  # another texture, the same image
        g.doc["textures"].append({"source": 0})

    glows = {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "emissiveTexture": {"index": 1}, "emissiveFactor": [1, 1, 1]}
    assert "something else" in why_kept(meshed(tmp_path, solid, worn, [glows], again), seen)


def test_a_colour_that_tints_the_picture_goes_into_it_once(tmp_path, solid, worn, seen, monkeypatch):
    given = []
    monkeypatch.setattr(likeness, "painted", lambda s, worn, *_: (given.append(worn) or worn, "as it was"))
    tint = [.5, .25, 1, 1]
    g = meshed(tmp_path, solid, worn, [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "baseColorFactor": tint}}])
    assert likeness.over(g, png(seen)) == {"picture": "as it was"}
    assert np.abs(linear(given[0] / 255) - linear(worn / 255) * tint[:3]).max() < .01
    assert g.doc["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"] == [1, 1, 1, 1] and (opened(g.picture(0)) == given[0]).all()


def test_two_halves_that_wear_the_same_places_keep_them(tmp_path, solid, worn, seen):
    p, f, uv = solid
    mirrored = np.concatenate([p, p * (-1, 1, 1)]), np.concatenate([f, f[:, ::-1] + len(p)]), np.concatenate([uv, uv])
    assert "the same places" in why_kept(meshed(tmp_path, mirrored, worn), seen)


def test_a_point_that_several_triangles_wear_is_painted_for_the_first(monkeypatch):
    monkeypatch.setattr(likeness, "TWICE", 1)
    rng, side = np.random.default_rng(3), 300
    uv = rng.random((400, 1, 2)) * .8 + rng.random((400, 3, 2)) * .2
    s, first = likeness.Solid(np.zeros((3, 3)), np.zeros((400, 3), int), uv), np.full((side, side), likeness.NOBODY)
    for part in covered(uv.reshape(-1, 2) * side, np.arange(1200).reshape(-1, 3), side, side):
        for x, y, t in zip(*part()[:3]):
            first[y, x] = min(first[y, x], t)
    assert (likeness._owners(s, side, side) == first).all()


def test_an_authors_photo_costs_no_more_than_a_picture_that_was_made(solid):
    big = io.BytesIO()
    Image.fromarray(picture(solid, lambda p: coloured(TRUE, p))).resize((6000, 4000)).save(big, "JPEG")
    tracemalloc.start()
    pic = likeness._seen(big.getvalue())
    on = np.zeros(pic.shape[:2], bool)
    on[300:900, 500:1500] = True
    ground = likeness.Ground(lab(pic / 255), on)
    most = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    assert max(pic.shape) == likeness.MOST and most < 5e8
    assert np.linalg.norm(ground.middle - lab(np.array(GROUND) / 255)) < 1


def test_a_failure_in_numbers_leaves_the_mesh_as_it_is_and_a_fault_of_ours_shows(tmp_path, solid, worn, seen, monkeypatch):
    def fails(*_):
        raise np.linalg.LinAlgError("no convergence")

    g = meshed(tmp_path, solid, worn)
    was = g.bytes()
    monkeypatch.setattr(likeness, "painted", fails)
    assert "couldn't be laid on it (LinAlgError: no convergence)" in likeness.over(g, png(seen))["picture"] and g.bytes() == was
    assert "can't be read" in likeness.over(g, b"no picture")["picture"]
    monkeypatch.setattr(likeness, "painted", lambda: None)
    with pytest.raises(TypeError):
        likeness.over(g, png(seen))
