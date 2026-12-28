"""How a head and a body that were made by themselves meet. The net that tells clothes from skin is a model that is fetched, so here colours tell it: the
clothes are blue."""

from __future__ import annotations

from dataclasses import replace
from types import SimpleNamespace

import numpy as np
import pytest
from test_persons import SKIN, by_colour, other

from palladion_materializer.recipes.colour import lab
from palladion_materializer.recipes.person import detect, head, make, neck, plain, stuffs, whole
from palladion_materializer.recipes.person import surface as S
from palladion_materializer.recipes.rays import across

BLUE, BROWN = np.array([50, 60, 130], "u1"), np.array([95, 60, 30], "u1")


@pytest.fixture(autouse=True)
def told_by_colour(monkeypatch):
    monkeypatch.setattr(detect, "stuffs", by_colour)


def round_(profile, colours, at, wide, n=160):
    """What goes round an axis through ``at``, by its radii, heights and colours."""
    r, z = np.array(profile, float).T * wide
    t = np.linspace(0, 2 * np.pi, n + 1)[:-1]
    p = np.stack([r[:, None] * np.cos(t), r[:, None] * np.sin(t), np.broadcast_to(z[:, None], (len(r), n))], -1).reshape(-1, 3) + at
    i, j = (v.ravel() for v in np.meshgrid(np.arange(len(r) - 1), np.arange(n), indexing="ij"))
    f = plain.three(np.stack([i * n + j, i * n + (j + 1) % n, (i + 1) * n + (j + 1) % n, (i + 1) * n + j], 1))
    uv = np.stack([np.stack([j, j + 1, j + 1, j], 1) / n, 1 - np.stack([i, i, i + 1, i + 1], 1) / (len(r) - 1)], -1)
    uv = np.concatenate([uv[:, [0, 1, 2]], uv[:, [0, 2, 3]]])
    s = S.Surface(p, f, uv, {"colour": np.zeros((1024, 1024, 3), "u1")})
    return S.painted(s, np.ones(len(f), bool), np.repeat(np.array(colours) / 255, n, 0))


def line(*ends, n=14):
    """Points along a line through ``ends``."""
    return np.concatenate([np.linspace(a, b, n, endpoint=False) for a, b in zip(ends, ends[1:])] + [np.array([ends[-1]], float)])


def dressed(its):
    """A body whose collar stands off its neck, and which has a head of its own over that."""
    at = its.at[152] + (0, .42 * its.wide, 0)
    cloth, skin = line((.95, -1.9), (.9, -.95), (.44, -.52), (.41, -.36), (.36, -.38)), line((.27, -.5), (.26, .1), (.5, .5), (.45, 1.1), (.02, 1.3))
    parts = [round_(cloth, np.tile(BLUE, (len(cloth), 1)), at, its.wide), round_(skin, np.tile(SKIN, (len(skin), 1)), at, its.wide)]
    pictures = {"colour": np.concatenate([p.pictures["colour"] for p in parts], 1)}
    return S.Surface(np.concatenate([p.points for p in parts]), np.concatenate([parts[0].faces, parts[1].faces + len(parts[0].points)]),
                     np.concatenate([p.uv * (.5, 1) + (.5 * i, 0) for i, p in enumerate(parts)]), pictures), at


@pytest.fixture(scope="module")
def person():
    """A head and a body that isn't its own, with three bones; and the marks."""
    theirs, its = other(turn=0)
    h = head.headed(plain.Face(), theirs, its)
    body, at = dressed(its)
    places = np.array([at + (0, 0, -1.2 * its.wide), at + (0, 0, -.45 * its.wide), at + (0, 0, .15 * its.wide)])
    up = (body.points[:, 2] - at[2]) / its.wide
    of_head, of_neck = np.clip((up + .4) / .5, 0, 1), np.clip((up + 1) / .5, 0, 1)
    body.bones = np.stack([1 - of_neck, of_neck - of_head * of_neck, of_head * of_neck], 1)
    tree = SimpleNamespace(names=["chest", "neck", "head"], places=places, parents=[-1, 0, 1])
    return h, body, tree, its


def turned(parts, tree, way, up=(0, 0, 1)):
    """Surfaces whose neck and head are each turned by half of ``way`` degrees."""
    a = np.radians(way) / 2
    k = np.cross(np.eye(3), up)
    m = np.eye(3) + np.sin(a) * k.T + (1 - np.cos(a)) * k.T @ k.T
    throat, top = tree.places[1:]
    first = lambda x: (x - throat) @ m.T + throat  # noqa: E731
    go = lambda x: np.stack([x, first(x), first((x - top) @ m.T + top)], 1)  # noqa: E731
    return [replace(p, points=(go(p.points) * p.bones[..., None]).sum(1)) for p in parts]


def backs(parts, middle, wide, way=0.0):
    """How many points of a picture show the back of a skin."""
    v = whole.View(parts, middle, wide, 260, way)
    n = np.concatenate([across(p.points, p.faces) for p in parts])
    f = v.face[v.face >= 0]
    return int((n[f] @ v.axes[1] > 0).sum()), len(f)


def test_no_pose_of_a_neck_shows_a_gap_and_the_clothes_stay_whole_and_where_they_are(person):
    h, body, tree, its = person
    face, rest, ours, worn, line_ = neck.joined(h, body, tree, (None, None))
    parts = [face, rest, ours, worn]
    middle = its.at[152] + (0, .3 * its.wide, -.15 * its.wide)
    for way, up in ((0, (0, 0, 1)), (55, (0, 0, 1)), (-55, (0, 0, 1)), (25, (1, 0, 0)), (-25, (1, 0, 0))):
        moved = turned(parts, tree, way, up)
        for side in (0, 60, -60, 180):
            back, all_ = backs(moved, middle, 1.1 * its.wide, side)
            assert back < 3e-4 * all_, (way, up, side)
    # All of the collar is there, up to its edge, and it doesn't turn along.
    top = body.points[:, 2][body.colours[:, 2] > body.colours[:, 0]].max()
    cloth = worn.points[worn.colours[:, 2] > 1.2 * worn.colours[:, 0]]
    assert abs(cloth[:, 2].max() - top) < .03 * its.wide
    way = np.arctan2(*(cloth - tree.places[1])[:, :2].T)
    held = [cloth[np.abs(way - a) < .2, 2].max() for a in (-2, 0, 2)]
    assert np.ptp(held) < .05 * its.wide and worn.bones[:, 2].max() < .02 and worn.bones[:, 1].max() <= neck.FOLLOWS + 1e-6


def test_what_a_head_ends_on_goes_with_it_in_every_pose_and_word():
    theirs, its = other(turn=0)
    h = head.headed(plain.Face(), theirs, its)
    s = h.rest
    edge = neck._open(s)
    on = S.Near(h.face.points, h.face.faces)
    far = np.linalg.norm(on.at(h.face.points, on(s.points[edge])) - s.points[edge], axis=1)
    rim = edge[far < 1e-6 * its.wide]
    assert len(rim) > .7 * len(edge) > 50  # its edge lies on our skin,
    for n in ("jawOpen", "mouthSmileLeft", "browInnerUp"):
        own = replace(h.face, points=h.face.points + h.face.shapes[n])
        there = S.Near(own.points, own.faces)
        moved = s.points[rim] + s.shapes[n][rim]
        assert np.linalg.norm(there.at(own.points, there(moved)) - moved, axis=1).max() < 2e-3 * its.wide, n  # and stays there


def test_hair_that_only_the_body_has_is_drawn_flat_in_the_colours_of_its_clothes(person):
    h, body, tree, its = person
    at = its.at[152] + (0, .42 * its.wide, 0)
    profile = line((.02, 1.0), (.15, .9), (.15, -.9), (.02, -.94))
    tail = round_(profile, np.tile(BROWN, (len(profile), 1)), at + (0, .56 * its.wide, 0), its.wide, 48)  # from the head to over the collar
    tail.points[:, 1] += 1.07 * np.clip(at[2] - .45 * its.wide - tail.points[:, 2], 0, None)
    hairy = S.Surface(np.concatenate([body.points, tail.points]), np.concatenate([body.faces, tail.faces + len(body.points)]), np.concatenate([body.uv * (.5, 1), tail.uv * (.5, 1) + (.5, 0)]),
                      {"colour": np.concatenate([body.pictures["colour"], np.repeat(tail.pictures["colour"], 2, 1)], 1)}, np.concatenate([body.bones, np.eye(3)[np.full(len(tail.points), 2)]]))
    worn = neck.joined(h, hairy, tree, (None, None), lambda *_: None)[3]
    behind = worn.points[:, 1] > at[1]
    assert (lab(worn.colours[behind])[:, 2] < 0).mean() > .97  # blue, and no brown
    back = lambda s: s.points[(np.abs(s.points[:, 0] - at[0]) < .1 * its.wide) & (s.points[:, 2] > at[2] - .7 * its.wide) & (s.points[:, 2] < at[2] - .5 * its.wide), 1].max()  # noqa: E731
    assert back(worn) < back(body) + .04 * its.wide


def test_what_a_picture_from_behind_says_is_checked_by_the_colours_of_the_one_from_before():
    said, c = np.zeros((900, 3)), np.repeat([(30.0, 5, -25), (70, 14, 18), (28, 10, 14)], 300, 0)
    said[:, stuffs.CLOTH] = 1.0  # all of it a coat, as to the net long hair is from behind
    own = [np.repeat([v], 300, 0) for v in c[[0, 300, 600]]]
    out = stuffs._checked(said, c, own)
    assert (out[600:].argmax(1) == stuffs.HAIR).all() and (out[:300] == said[:300]).all() and out[600:].sum(1).max() < .5


def test_a_smile_at_rest_is_taken_from_the_rest_and_given_to_the_smile():
    f, (_, its) = plain.Face(), other(1, 0, (0, 0, 0))
    shapes = {n: f.shape(n) for n in (*head.SMILES, "jawOpen")}
    smiles = f.points + .5 * (shapes["mouthSmileLeft"] + shapes["mouthSmileRight"])
    much = head._smiles(f, smiles, shapes, its.wide)
    assert .3 < much - head._smiles(f, f.points, shapes, its.wide) < .7
    shapes[head.REST] = head._straight(f, smiles, shapes, much, its) - smiles
    rest, goes = head._rested(smiles, shapes, much)
    assert head._smiles(f, rest, goes, its.wide) < .06 and head.REST not in goes and (goes["jawOpen"] == shapes["jawOpen"]).all()
    full = rest + goes["mouthSmileLeft"] + goes["mouthSmileRight"] - smiles - shapes["mouthSmileLeft"] - shapes["mouthSmileRight"]
    shows = ~f.inner & ~f.behind
    assert np.abs(full[shows]).max() < .02 * its.wide  # at 1 it is as wide as it was; the lips alone were shut anew


def test_a_nose_is_laid_on_one_like_a_ball_without_a_fold():
    face, (theirs, its) = plain.Face(), other(turn=0)
    tip, wide = its.at[1], its.wide
    p = theirs.points.copy()
    out = p - (tip + (0, .10 * wide, 0))
    far = np.linalg.norm(out, axis=1, keepdims=True)
    ball = np.where((far < .16 * wide) & (p[:, 1:2] < tip[1] + .12 * wide), tip + (0, .10 * wide, 0) + out / far * .16 * wide, p)
    h = head.headed(face, replace(theirs, points=ball), its)
    may = ~face.inner & ~face.behind & (face.edge > .02) & (face.lining < .01)
    nose = may & (np.linalg.norm(h.at_rest - tip, axis=1) < .22 * wide)
    long = np.linalg.norm(np.diff(h.at_rest[face.three[nose[face.three].all(1)]][:, [0, 1, 2, 0]], axis=1), axis=2)
    assert long.max() < .06 * wide  # and nothing of it is drawn far in
    assert nose.sum() > 500 and head._folded(face, h.at_rest, nose).sum() < .01 * nose.sum()


def test_a_figure_that_leans_with_its_soles_is_turned_upright():
    rng = np.random.default_rng(0)
    y, x = np.meshgrid(np.linspace(-.18, .10, 40), np.linspace(-.05, .05, 16))
    sole = np.concatenate([np.stack([x.ravel() + side, y.ravel(), np.zeros(x.size)], 1) for side in (-.12, .12)])
    trunk = rng.normal(0, .08, (3000, 3)) * (1, .6, 0) + np.c_[np.zeros((3000, 2)), rng.uniform(.1, 1.7, 3000)]
    feet = np.concatenate([sole, sole + (0, 0, .06)])
    left = np.r_[feet[:, 0] > 0, np.zeros(len(trunk), bool)]
    bones = np.stack([left, np.r_[feet[:, 0] < 0, np.zeros(len(trunk), bool)], np.r_[np.zeros(len(feet), bool), np.ones(len(trunk), bool)]], 1) * 1.0
    a, p = np.radians(11), np.concatenate([feet, trunk])
    lean = np.array([[1, 0, 0], [0, np.cos(a), -np.sin(a)], [0, np.sin(a), np.cos(a)]])
    of = lambda x: np.degrees(make._lean(S.Surface(x, np.zeros((0, 3), int), np.zeros((0, 3, 2)), bones=bones), SimpleNamespace(names=["leftFoot", "rightFoot", "hips"])))  # noqa: E731
    assert abs(of(p)) < .1 and abs(of(p @ lean.T) - 11) < .1
    flat = p * np.r_[np.tile([(1, 1, 0)], (len(feet), 1)), np.ones((len(trunk), 3))]  # a sole alone, all of it in one line from aside
    assert make._lean(S.Surface(flat, np.zeros((0, 3), int), np.zeros((0, 3, 2)), bones=bones), SimpleNamespace(names=["leftFoot", "rightFoot", "hips"])) is None


def test_a_neck_ends_under_an_ear_with_its_lobe():
    way, high = np.linspace(-np.pi, np.pi, 73)[:-1], np.linspace(-.5, 1.5, 81)
    a, h_ = np.meshgrid(way, high, indexing="ij")
    ear = (np.abs(np.abs(a) - np.pi / 2) < .3) & (h_ > .6) & (h_ < 1.2)  # it stands off at both sides, but for its lobe, which hangs on the head
    lobe = (np.abs(np.abs(a) - np.pi / 2) < .3) & (h_ > .4) & (h_ < .6)
    far = np.full(a.shape, .5) + .2 * lobe
    hit = neck.Hit(far, np.eye(3)[np.full(a.shape, stuffs.SKIN)], np.zeros((*a.shape, 3)), 0 * far, far < 0, .2 * ear)
    fan = neck.Fan(np.zeros(3), np.eye(3), .5)
    marks_ = SimpleNamespace(at=np.zeros((478, 3)))
    marks_.at[[234, 454]] = (-.5, 0, .9), (.5, 0, .9)
    most = neck._under_ears(hit, fan, marks_, way, high, 1.0)
    beside = np.abs(np.abs(way) - np.pi / 2)
    assert most[beside < .25].max() < .4 and most[beside > 1.4].min() > 1  # and elsewhere it may go as high as it did


def test_what_is_too_little_to_go_by_is_let_be_or_said():
    few, mean = np.eye(3)[np.zeros(8, int)], S.mean_of(np.zeros((0, 3), int), 8)
    face = np.random.default_rng(0).normal(size=(468, 3))
    assert stuffs._bearded(few, face[:8], face[:8], mean, face, 1.0) is few
    away = np.zeros((5, 3))
    points, shapes = head._rested(away, {"mouthSmileLeft": away + 1.0}, .5)  # far from the mouth nothing went with the smile that was taken out
    assert (points == away).all() and (shapes["mouthSmileLeft"] == 1.5).all()


def test_a_neck_lies_so_far_in_under_a_beard_that_it_turns_free_of_it():
    way = np.linspace(-np.pi, np.pi, neck.AROUND + 1)[:-1]
    hair = np.repeat((np.abs(way) > np.radians(80))[:, None], 80, 1)  # it goes round the front, there further out than at the sides, and ends above
    hair[:, 60:] = False
    far = np.repeat((.45 + .15 * np.clip(-np.cos(way), 0, 1))[:, None], 80, 1)
    round_way = np.repeat(way[:, None], 80, 1)
    most = neck._under_hair(far, hair, round_way, 1.0, (.01, .01))
    behind = neck._under_hair(far, hair, np.zeros_like(far), 1.0, (.01, .01))  # hair that goes round the back is as round as the neck in it
    assert np.abs(behind - far)[hair].max() < .01
    assert np.isinf(most[~hair]).all() and (most[hair] < far[hair]).all()
    deep = np.abs(way) > np.radians(100)
    for turn in np.radians((-28, 0, 28)):  # half of a wide turn of the head
        under = np.stack([np.interp(way + turn, way, far[:, k], period=2 * np.pi) for k in range(40)], 1)
        assert (most[deep, :40] < under[deep] - .05).all()


def test_skin_beside_a_garment_is_rid_of_what_the_garment_left_on_it():
    theirs, its = other(turn=0)
    at = its.at[152]
    profile = line((.3, .6), (.3, -.1), (.3, -.13), (.3, -.5), n=20)
    c = np.repeat(np.stack([SKIN, SKIN * .4 + BLUE * .6, BLUE]), [20, 20, 21], 0)  # between the two a border in colours of both
    s = round_(profile, c, at, its.wide)
    what = np.eye(3)[np.where(np.repeat(np.arange(61), 160) < 40, stuffs.SKIN, stuffs.CLOTH)]
    new = neck.unstained(s, what, its, its.wide)
    row = lambda q, k: lab(q.colours.reshape(61, 160, 3)[k])[..., 1:].mean((0, 1))  # noqa: E731
    skin, blue = lab(SKIN / 255)[1:], lab(BLUE / 255)[1:]
    assert np.linalg.norm(row(s, slice(22, 36)) - skin) > 15 and np.linalg.norm(row(new, slice(22, 36)) - skin) < 6
    assert np.linalg.norm(row(new, slice(44, 60)) - blue) < 4
    alone = s.only(np.repeat(np.arange(60) >= 20, 160)[s.faces.min(1)])  # none of its skin there is clean
    far = round_(line((.3, .4), (.3, .3), n=20), np.tile(SKIN, (21, 1)), at, its.wide)
    both = S.Surface(np.concatenate([alone.points, far.points]), np.concatenate([alone.faces, far.faces + len(alone.points)]), np.concatenate([alone.uv * (.5, 1), far.uv * (.5, 1) + (.5, 0)]),
                     {"colour": np.concatenate([alone.pictures["colour"], far.pictures["colour"]], 1)})
    high = (both.points[:, 2] - at[2]) / its.wide
    is_, edge = np.eye(3)[np.where(high < -.13 + 1e-6, stuffs.CLOTH, stuffs.SKIN)], (high < 0) & (high > -.13 + 1e-6)
    assert edge.sum() > 100 and np.linalg.norm(lab(neck.unstained(both, is_, its, its.wide).colours)[edge, 1:].mean(0) - skin) < 6


def test_in_a_hood_the_head_keeps_its_own_skin_and_the_neck_stays_below_the_eyes(person):
    h, body, tree, its = person
    at = its.at[152] + (0, .42 * its.wide, 0)
    profile = line((.95, -1.9), (.9, -.95), (.62, -.5), (.75, .1), (.80, .7), (.5, 1.4), (.02, 1.5))
    hood = round_(profile, np.tile(BLUE, (len(profile), 1)), at, its.wide)
    m = (hood.points[hood.faces].mean(1) - at) / its.wide
    hood = hood.only(~((m[:, 1] < -.35) & (m[:, 2] > -.35) & (m[:, 2] < 1.2)))  # open before the face
    skin = body.only(body.colours[body.faces[:, 0], 0] > body.colours[body.faces[:, 0], 2])
    worn = S.Surface(np.concatenate([hood.points, skin.points]), np.concatenate([hood.faces, skin.faces + len(hood.points)]), np.concatenate([hood.uv * (.5, 1), skin.uv * (.5, 1) + (.5, 0)]),
                     {"colour": np.concatenate([hood.pictures["colour"], np.broadcast_to(SKIN, (1024, 1024, 3))], 1)}, np.concatenate([np.eye(3)[np.full(len(hood.points), 0)], skin.bones]))
    face, rest, ours, _, its_neck = neck.joined(h, worn, tree, (None, None))
    assert its_neck.hood[np.abs(np.abs(its_neck.way) - np.radians(90)) < .2].min() > .5  # at its sides too, where a head is in it
    eyes = its.at[[468, 473], 2].mean()
    before = ours.points[:, 1] < at[1] - .25 * its.wide
    assert ours.points[before, 2].max() < eyes - .1 * its.wide
    alone = neck.joined(h, body, tree, (None, None))[1]
    size = lambda s: np.linalg.norm(across(s.points, s.faces), axis=1).sum()  # noqa: E731
    assert size(rest) > .9 * size(alone)


@pytest.mark.parametrize(("hood", "least", "most"), [(0.0, -.02, .02), (1.0, .01, .10)])
def test_skin_ends_at_a_collar_where_the_neck_waits_for_it_and_in_a_hood_a_little_before(hood, least, most):
    at, n, edge = np.zeros(3), 120, .1
    z = np.linspace(-.5, .9, 281)
    s = round_(np.stack([np.full(281, .3), z], 1), np.where(z[:, None] < edge, BLUE, SKIN), at, 1.0, n)
    what = np.eye(3)[np.where(np.repeat(z, n) < edge, stuffs.CLOTH, stuffs.SKIN)]
    way, high = np.linspace(-np.pi, np.pi, neck.AROUND + 1)[:-1], np.linspace(-.6, 1, 80)
    grid = np.full((neck.AROUND, 80), .3)
    its = neck.Neck(neck.Fan(at, np.eye(3), 1.0), way, high, grid, grid > 0, np.full(neck.AROUND, 0.0), grid * np.nan, np.full(neck.AROUND, -.2), grid * 0, np.full(neck.AROUND, hood))
    left, _ = neck.of_head(s, what, its, SimpleNamespace(far=grid), 1.0)
    assert least < left.points[:, 2].min() - edge < most


def test_a_bald_skull_that_is_half_taken_for_a_cap_stays_whole():
    z, n = np.linspace(-.5, .9, 141), 120
    s = round_(np.stack([np.full(141, .3), z], 1), np.tile(SKIN, (141, 1)), np.zeros(3), 1.0, n)
    what = np.zeros((len(s.points), 3))
    some = (np.repeat(z, n) > .1) & (np.arange(len(s.points)) % n < 20)
    what[:, stuffs.CLOTH] = np.where(some, .45, 0)
    what[:, stuffs.SKIN] = 1 - what[:, stuffs.CLOTH]
    way, high, grid = np.linspace(-np.pi, np.pi, neck.AROUND + 1)[:-1], np.linspace(-.6, 1, 80), np.full((neck.AROUND, 80), .3)
    its = neck.Neck(neck.Fan(np.zeros(3), np.eye(3), 1.0), way, high, grid, grid > 0, np.full(neck.AROUND, 0.0), grid * np.nan, np.full(neck.AROUND, -.2), grid * 0, np.zeros(neck.AROUND))
    left, _ = neck.of_head(s, what, its, SimpleNamespace(far=grid), 1.0)
    skull = s.points[s.faces][..., 2].min(1) > .02
    assert (left.points[left.faces][..., 2].min(1) > .02).sum() == skull.sum()
    cap = np.where(some[:, None], np.eye(3)[stuffs.CLOTH], np.eye(3)[stuffs.SKIN])  # and a cap goes where a cap is seen
    assert (neck.of_head(s, cap, its, SimpleNamespace(far=grid), 1.0)[0].points[:, 2] > .02).sum() < .9 * (left.points[:, 2] > .02).sum()


def test_a_button_stays_and_a_scrap_that_the_cut_left_goes():
    n, edge, grid = 120, .1, np.full((neck.AROUND, 80), .3)
    z = np.linspace(-1.9, .9, 281)
    ring = lambda at, r, k: round_(np.stack([np.full(k, r), np.linspace(-r, r, k)], 1), np.tile(BLUE, (k, 1)), np.array(at, float), 1.0, 24)  # noqa: E731
    coat = round_(np.stack([np.full(281, .3), z], 1), np.where(z[:, None] < edge, BLUE, SKIN), np.zeros(3), 1.0, n)
    pieces = [coat, ring((.34, 0, -.4), .02, 5), ring((.34, 0, -1.7), .02, 5), ring((0, .34, edge), .02, 21)]  # two buttons, and what lies across the line
    start = np.cumsum([0, *(len(p.points) for p in pieces)])
    s = S.Surface(np.concatenate([p.points for p in pieces]), np.concatenate([p.faces + k for p, k in zip(pieces, start)]), np.concatenate([p.uv for p in pieces]),
                  coat.pictures)
    what = np.eye(3)[np.where((s.points[:, 2] < edge) | (np.arange(len(s.points)) >= start[1]) & (np.arange(len(s.points)) < start[3]), stuffs.CLOTH, stuffs.SKIN)]
    way, high = np.linspace(-np.pi, np.pi, neck.AROUND + 1)[:-1], np.linspace(-.6, 1, 80)
    its = neck.Neck(neck.Fan(np.zeros(3), np.eye(3), 1.0), way, high, grid, grid > 0, np.full(neck.AROUND, .1), grid * np.nan, np.full(neck.AROUND, -.2), grid * 0,
                    np.zeros(neck.AROUND))
    left, _ = neck.of_body(s, what, its, 1.0, np.ones(len(s.points), bool), np.zeros(len(s.points), bool))
    p = left.points[np.unique(left.faces)]
    there = lambda at: (np.linalg.norm(p - at, axis=1) < .03).sum()  # noqa: E731
    assert there((.34, 0, -.4)) == there((.34, 0, -1.7)) == 5 * 24 and there((0, .34, edge)) == 0 and np.abs(p[:, 2]).max() > 1.8
    bust = s.only(s.points[s.faces][..., 2].min(1) > 0)
    n = len(bust.points)
    with pytest.raises(S.Nothing, match="of the body nothing is left"):
        neck.of_body(bust, np.eye(3)[np.full(n, stuffs.SKIN)], its, 1.0, np.ones(n, bool), np.zeros(n, bool))


def test_the_skull_is_the_heads_down_to_where_it_goes_over_into_a_neck():
    high, ears = np.linspace(-.6, 1.4, 200), 1.0
    flares = np.interp(high, [-.6, -.2, .4, .6, 1.4], [.8, .4, .4, .9, .95])  # shoulders, a neck, the skull
    hit = lambda far: SimpleNamespace(far=np.tile(far, (neck.AROUND, 1)))  # noqa: E731
    ends = neck._skull(hit(flares), high, ears, 1.0)
    assert .38 < ends.min() and ends.max() < .5
    stout = neck._skull(hit(np.full(200, .5)), high, ears, 1.0)  # as wide as his head
    assert abs(stout - .75).max() < .01
    beside = neck._skull(hit(.2 * flares), high, ears, 1.0)  # the axis touches the neck from outside
    assert abs(beside - .75).max() < .01
    short = np.where(high < .45, np.nan, flares)  # a head that was made without a neck: ours goes up to where it can end under it
    assert neck._skull(hit(short), high, ears, 1.0).min() > .55
    some = flares.copy()
    some[60] = np.nan  # a hole in a mesh is no skull
    assert abs(neck._skull(hit(some), high, ears, 1.0) - ends).max() < .01


def test_a_bald_skull_that_shows_in_its_hair_is_whole_and_turns_with_the_head(person):
    h, body, tree, its = person
    _, rest, ours, _, its_neck = neck.joined(h, body, tree, (None, None))
    behind = np.abs(its_neck.way) < np.radians(60)
    ears = np.median(its_neck.fan.of(its.at[[234, 454]])[1])
    assert its_neck.line[behind].max() < ears - .2 * its.wide
    skull = h.rest.points[(h.rest.points[:, 1] > its.at[152, 1] + .6 * its.wide) & (h.rest.points[:, 2] > its.at[[234, 454], 2].mean() - .1 * its.wide)]
    near = S.Near(rest.points, rest.faces)
    assert len(skull) > 50 and np.linalg.norm(near.at(rest.points, near(skull)) - skull, axis=1).max() < .02 * its.wide
