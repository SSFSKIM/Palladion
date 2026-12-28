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


def posed(folder, solid, own, seen, **parameters):
    p, f, uv = solid
    folder.mkdir(exist_ok=True)
    source = file(folder / "in.glb", {"points": p @ own.T * 1.7 + (3, 0, .85), "faces": f, "uv": uv, "material": 0}, pictures=[coat(solid, colour)],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0}}])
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


def test_one_that_the_picture_doesn_t_show_keeps_the_front_that_its_service_gives(tmp_path, solid):
    said, points = posed(tmp_path, solid, stand.about_up(90), np.full((500, 640, 3), 205, "u1"), front="+x")
    assert "as the service had it" in said
    assert np.median(cKDTree(solid[0]).query(points)[0]) < .001
