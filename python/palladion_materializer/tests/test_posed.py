"""A mesh that a service gives, turned to where the picture has it."""

import json

import numpy as np
import pytest
from scipy.spatial import cKDTree
from test_likeness import GROUND, coat, picture
from test_recipes import ball, file, png

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes import stand
from palladion_materializer.recipes.glb import Glb


@pytest.fixture(scope="module")
def solid():
    """A head to our left, a body and a tail: no side of it is like another."""
    parts = [ball(24, .25), ball(14, .13, np.array([-.3, .2, .1])), ball(10, .07, np.array([.36, .05, -.12]))]
    shift = np.cumsum([0, *(len(p) for p, _, _ in parts)])
    p = np.concatenate([p for p, _, _ in parts])
    p -= (p.min(0) + p.max(0)) / 2
    return p / np.ptp(p, 0).max(), np.concatenate([f + s for (_, f, _), s in zip(parts, shift)]), np.concatenate([uv * (.33, 1) + (.33 * i, 0) for i, (_, _, uv) in enumerate(parts)])


def colour(p):
    return np.where(p[:, :1] < -.2, (200, 170, 60), np.where(p[:, 1:2] < 0, (150, 60, 40), (60, 90, 150)))


def posed(folder, solid, own, seen, beside=None, use={}, wear=lambda uv: uv, colour=colour, **parameters):
    """``beside``: points and faces that hang there, too. ``use``, ``wear``: how the material says that its picture lies, and how the file has it."""
    p, f, uv = solid
    folder.mkdir(exist_ok=True)
    it = {"points": p @ own.T * 1.7 + (3, 0, .85), "faces": f, "uv": wear(uv), "material": 0}
    if beside is not None:
        it |= {"points": np.concatenate([it["points"], beside[0]]), "faces": np.concatenate([f, beside[1] + len(p)]), "uv": np.concatenate([it["uv"], np.full((len(beside[0]), 2), .5)])}
    source = file(folder / "in.glb", it, pictures=[coat(solid, colour)],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0, **use}, "metallicFactor": 0}}])
    (folder / "seen.png").write_bytes(png(seen))
    (folder / "job.json").write_text(json.dumps({"recipe": {"name": "posed", "version": DEFAULT["posed"].version, "parameters": parameters}, "form": None,
                                                 "inputs": [["mesh", str(source)], ["picture", str(folder / "seen.png")]]}))
    done = recipes.run(folder)
    assert done["ok"], done
    (d,) = Glb.read(folder / "out/posed.glb").drawn()
    return done["tools"]["posed"], d.points[np.unique(d.faces)]


@pytest.mark.parametrize("front, yaw", [("+z", 35), ("+x", 90 - 20)])
def test_it_stands_as_the_picture_shows_it_and_has_the_generators_size(tmp_path, solid, front, yaw):
    seen = picture(solid, colour)
    dark = np.linspace(1, .72, seen.shape[1])[None, :, None]  # a studio's wall darkens to a side
    seen = np.where((seen == GROUND).all(2, keepdims=True), seen * dark, seen).astype("u1")
    said, points = posed(tmp_path, solid, stand.about_up(yaw), seen, front=front)
    assert "as the picture has it" in said, said
    far = cKDTree(solid[0]).query(points)[0]
    assert np.median(far) < .012 and np.isclose(np.ptp(points, 0).max(), 1, atol=1e-3)  # of a thing 1 wide


def test_a_thing_that_looks_the_same_from_behind_keeps_its_service_s_front(tmp_path):
    """Of one colour all over, its outline is that of its other side."""
    p, f, uv = ball(24, .4)
    p = p * (1, 1.2, .8) + np.stack([np.zeros(len(p)), np.zeros(len(p)), .1 * (p[:, 2] > 0) * p[:, 2]], 1)
    alone = p / np.ptp(p, 0).max(), f, uv
    one = lambda p: np.full((len(p), 3), (170, 120, 90))  # noqa: E731
    for turn in (0, 6):
        said, points = posed(tmp_path / str(turn), alone, stand.about_up(turn), picture(alone, one), colour=one, upright=True)
        turned = float(said.split("turned by ")[1].split()[0])
        assert abs(turned) < 90, said


@pytest.mark.parametrize("what", ["a loose speck", "a point that no triangle has"])
def test_what_hangs_far_off_makes_it_neither_small_nor_stand_aside(tmp_path, solid, what):
    speck = ball(3, .003, (12, 4, -7))
    said, points = posed(tmp_path, solid, stand.about_up(35), picture(solid, colour), beside=(speck[0], speck[1] if "speck" in what else np.zeros((0, 3), int)))
    assert "as the picture has it" in said, said
    assert np.median(cKDTree(solid[0]).query(points)[0]) < .012 and np.isclose(np.ptp(points, 0).max(), 1, atol=1e-3)


def test_a_picture_that_is_moved_over_it_is_read_where_it_lies(tmp_path, solid):
    """Its layout is stored small in a corner, turned over and a tile further on, and the material says how it is meant."""
    use = {"extensions": {"KHR_texture_transform": {"offset": [1, 1], "scale": [2, -1]}}}
    said, points = posed(tmp_path, solid, stand.about_up(200), picture(solid, colour), use=use, wear=lambda uv: np.stack([uv[:, 0] / 2, 1 - uv[:, 1]], 1))
    assert "as the picture has it" in said and np.median(cKDTree(solid[0]).query(points)[0]) < .012, said


def test_one_that_the_picture_doesn_t_show_keeps_the_front_that_its_service_gives(tmp_path, solid):
    said, points = posed(tmp_path, solid, stand.about_up(90), np.full((500, 640, 3), 205, "u1"), front="+x")
    assert "as the service had it" in said
    assert np.median(cKDTree(solid[0]).query(points)[0]) < .001
