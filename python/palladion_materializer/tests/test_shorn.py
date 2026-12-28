"""A picture that loses its whiskers and loose hairs, and nothing else."""

import json

import numpy as np
from PIL import Image, ImageDraw

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT

GROUND, FUR = (205, 208, 212), (150, 100, 60)


def animal(whiskers: bool, coat=FUR, ground=GROUND):
    im = Image.new("RGB", (900, 700), ground)
    d = ImageDraw.Draw(im)
    for k in range(5) if whiskers else ():
        d.line([(300, 300), (90, 180 + 60 * k)], (60, 50, 45), 2)
        d.line([(320, 330), (520, 440 + 20 * k)], (250, 250, 250), 2)  # some lie before its body
    d.ellipse((250, 200, 700, 600), coat)
    d.polygon([(640, 260), (820, 60), (690, 330)], coat)  # an ear, whose end is as thin as a whisker
    return im


def shorn(folder, im):
    folder.mkdir()
    im.save(folder / "in.png")
    (folder / "job.json").write_text(json.dumps({"recipe": {"name": "shorn", "version": DEFAULT["shorn"].version, "parameters": {}}, "form": None,
                                                 "inputs": [["picture", str(folder / "in.png")]]}))
    done = recipes.run(folder)
    assert done["ok"], done
    return np.asarray(Image.open(folder / "out/shorn.png")).astype(int), done["tools"]["shorn"]


def test_whiskers_get_the_grounds_colour_and_the_body_is_as_it_was(tmp_path):
    bare, was = (np.asarray(animal(w)).astype(int) for w in (False, True))
    new, said = shorn(tmp_path / "a", animal(True))
    beside = (bare == GROUND).all(2)
    hairs, left = (np.abs(x - bare).max(2) * beside > 12 for x in (was, new))
    assert hairs.sum() > 1000 and left.sum() < .03 * hairs.sum() and "were hairs" in said, left.sum()  # where they leave the body a stub may stay
    assert (new == was)[~beside].all()  # those before the body, too


def test_grey_hair_before_a_grey_ground_is_no_loose_hair(tmp_path):
    im = animal(False, coat=(208, 210, 214))
    d = ImageDraw.Draw(im)
    for x in range(330, 620, 9):
        d.line([(x, 260), (x + 30, 540)], (120, 122, 126), 3)
    new, _ = shorn(tmp_path / "a", im)
    assert (new == np.asarray(im))[280:520, 380:600].all()


def test_a_ground_that_isn_t_plain_leaves_the_picture_as_it_was(tmp_path):
    im = animal(True)
    d = ImageDraw.Draw(im)
    for y in range(0, 700, 28):
        d.line([(0, y), (900, y + 9)], (90, 60, 40), 3)
    new, said = shorn(tmp_path / "a", im)
    assert (new == np.asarray(im)).all() and "as it was" in said
